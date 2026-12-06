#include "gear/js_translation_source.h"

#include "bindings/candidate_spec.h"
#include "lib/js/class.h"

namespace rime {
namespace js {
namespace {

// The iterable holds the translation; each iterator takes a copy and walks it.
// A rime translation is single-pass, so it only supports one live iteration.
using TranslationHolder = an<Translation>;

JSClassID g_iterable_class = 0;
JSClassID g_iterator_class = 0;

void DestroyTranslationHolder(JSRuntime* /*runtime*/, JSValue object) {
    delete static_cast<TranslationHolder*>(
        JS_GetOpaque(object, g_iterable_class));
}

struct IteratorState {
    explicit IteratorState(an<Translation> source)
        : translation(std::move(source)) {}
    an<Translation> translation;
};

void DestroyIteratorState(JSRuntime* /*runtime*/, JSValue object) {
    delete static_cast<IteratorState*>(JS_GetOpaque(object, g_iterator_class));
}

JSValue Done(JSContext* ctx) {
    Value result = NewObject(ctx);
    SetProperty(ctx, result.get(), "done", NewBool(ctx, true).get());
    return result.release();
}

JSValue NextCandidate(JSContext* ctx,
                      JSValueConst this_value,
                      int /*argc*/,
                      JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        auto* state = static_cast<IteratorState*>(
            JS_GetOpaque2(ctx, this_value, g_iterator_class));
        if (!state) {
            return JS_ThrowTypeError(ctx, "not a translation iterator");
        }
        // A translation may report no current candidate without being done, so
        // keep advancing until there is one or it gives up. This mirrors how
        // the menu walks a translation.
        while (!state->translation->exhausted()) {
            const an<Candidate> candidate = state->translation->Peek();
            state->translation->Next();
            if (!candidate) {
                continue;
            }
            Value result = NewObject(ctx);
            SetProperty(ctx, result.get(), "done", NewBool(ctx, false).get());
            SetProperty(ctx, result.get(), "value",
                        CandidateToValue(ctx, candidate).get());
            return result.release();
        }
        return Done(ctx);
    });
}

// Called with the iterable as `this`.
JSValue StartIteration(JSContext* ctx,
                       JSValueConst this_value,
                       int /*argc*/,
                       JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        auto* holder = static_cast<TranslationHolder*>(
            JS_GetOpaque2(ctx, this_value, g_iterable_class));
        if (!holder) {
            return JS_ThrowTypeError(ctx, "not a translation");
        }
        JSValue iterator = JS_NewObjectClass(ctx, g_iterator_class);
        if (JS_IsException(iterator)) {
            return iterator;
        }
        if (JS_SetOpaque(iterator, new IteratorState(*holder)) < 0) {
            JS_FreeValue(ctx, iterator);
            return JS_ThrowInternalError(ctx, "cannot attach iterator state");
        }
        return iterator;
    });
}

}  // namespace

void RegisterTranslationIterable(JSContext* ctx,
                                 JSAtom iterator_atom,
                                 JSClassID* iterable_id,
                                 JSClassID* iterator_id) {
    DefineClass(ctx, "Translation", iterable_id, nullptr, 0,
                DestroyTranslationHolder);
    static const Method kIteratorMethods[] = {
        {"next", NextCandidate, 0},
    };
    DefineClass(ctx, "TranslationIterator", iterator_id, kIteratorMethods, 1,
                DestroyIteratorState);
    g_iterable_class = *iterable_id;
    g_iterator_class = *iterator_id;

    // The iterable is recognised by the iterator protocol, not by a method
    // name, so its entry point is installed under Symbol.iterator.
    JSValue prototype = JS_GetClassProto(ctx, g_iterable_class);
    JSValue start =
        JS_NewCFunction(ctx, StartIteration, "[Symbol.iterator]", 0);
    if (JS_IsException(start)) {
        JS_FreeValue(ctx, prototype);
        ThrowPending(ctx);
    }
    // Takes ownership of start, whether it succeeds or not.
    if (JS_DefinePropertyValue(ctx, prototype, iterator_atom, start,
                               JS_PROP_CONFIGURABLE | JS_PROP_WRITABLE) < 0) {
        JS_FreeValue(ctx, prototype);
        ThrowPending(ctx);
    }
    JS_FreeValue(ctx, prototype);
}

JSValue MakeTranslationIterable(JSContext* ctx,
                                const Classes& classes,
                                an<Translation> translation) {
    JSValue iterable = JS_NewObjectClass(ctx, classes.translation);
    if (JS_IsException(iterable)) {
        return iterable;
    }
    if (JS_SetOpaque(iterable, new TranslationHolder(std::move(translation))) <
        0) {
        JS_FreeValue(ctx, iterable);
        return JS_ThrowInternalError(ctx, "cannot attach translation");
    }
    return iterable;
}

}  // namespace js
}  // namespace rime
