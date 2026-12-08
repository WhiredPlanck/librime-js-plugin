#include "gear/js_translation_source.h"

#include <memory>
#include <vector>

#include "bindings/candidate_view.h"
#include "bindings/rime_module.h"
#include "lib/js/class.h"

namespace rime {
namespace js {
namespace {

struct IterableState {
    std::shared_ptr<Tee> tee;
    LeaseRef lease;
};

struct IteratorState {
    std::shared_ptr<Tee> tee;
    LeaseRef lease;
};

void DestroyIterableState(JSRuntime* runtime, JSValue object) {
    delete static_cast<IterableState*>(
        JS_GetOpaque(object, Bindings(runtime).translation));
}

void DestroyIteratorState(JSRuntime* runtime, JSValue object) {
    delete static_cast<IteratorState*>(
        JS_GetOpaque(object, Bindings(runtime).translation_iterator));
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
            JS_GetOpaque2(ctx, this_value, Bindings(ctx).translation_iterator));
        if (!state) {
            return JS_ThrowTypeError(ctx, "not a translation iterator");
        }
        const an<Candidate> candidate =
            PullFromTee(*state->tee, state->tee->position);
        if (!candidate) {
            return Done(ctx);
        }
        Value result = NewObject(ctx);
        SetProperty(ctx, result.get(), "done", NewBool(ctx, false).get());
        SetProperty(ctx, result.get(), "value",
                    CandidateToView(ctx, Bindings(ctx).candidate_view,
                                    candidate, state->lease)
                        .get());
        return result.release();
    });
}

// Called with the iterable as `this`.
JSValue StartIteration(JSContext* ctx,
                       JSValueConst this_value,
                       int /*argc*/,
                       JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        auto* holder = static_cast<IterableState*>(
            JS_GetOpaque2(ctx, this_value, Bindings(ctx).translation));
        if (!holder) {
            return JS_ThrowTypeError(ctx, "not a translation");
        }
        JSValue iterator =
            JS_NewObjectClass(ctx, Bindings(ctx).translation_iterator);
        if (JS_IsException(iterator)) {
            return iterator;
        }
        if (JS_SetOpaque(iterator,
                         new IteratorState{holder->tee, holder->lease}) < 0) {
            JS_FreeValue(ctx, iterator);
            return JS_ThrowInternalError(ctx, "cannot attach iterator state");
        }
        return iterator;
    });
}

}  // namespace

an<Candidate> PullFromTee(Tee& tee, size_t& position) {
    if (position < tee.seen.size()) {
        return tee.seen[position++];
    }
    // A translation may report no current candidate without being done, so
    // keep advancing until there is one or it gives up.
    while (!tee.upstream->exhausted()) {
        an<Candidate> candidate = tee.upstream->Peek();
        tee.upstream->Next();
        if (!candidate) {
            continue;
        }
        tee.seen.push_back(candidate);
        position = tee.seen.size();
        return candidate;
    }
    return nullptr;
}

class TeeTranslation : public Translation {
public:
    explicit TeeTranslation(std::shared_ptr<Tee> tee) : tee_(std::move(tee)) {
        Next();
    }

    bool Next() override {
        if (exhausted()) {
            return false;
        }
        candidate_ = PullFromTee(*tee_, position_);
        set_exhausted(!candidate_);
        return !exhausted();
    }

    an<Candidate> Peek() override { return candidate_; }

private:
    std::shared_ptr<Tee> tee_;
    size_t position_ = 0;
    an<Candidate> candidate_;
};

an<Translation> MakeTeeTranslation(std::shared_ptr<Tee> tee) {
    return New<TeeTranslation>(std::move(tee));
}

void RegisterTranslationIterable(JSContext* ctx,
                                 JSAtom iterator_atom,
                                 Classes& classes) {
    DefineClass(ctx, "Translation", &classes.translation, nullptr, 0,
                DestroyIterableState);
    static const Method kIteratorMethods[] = {
        {"next", NextCandidate, 0},
    };
    DefineClass(ctx, "TranslationIterator", &classes.translation_iterator,
                kIteratorMethods, 1, DestroyIteratorState);

    // The iterable is recognised by the iterator protocol, not by a method
    // name, so its entry point is installed under Symbol.iterator.
    JSValue prototype = JS_GetClassProto(ctx, classes.translation);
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
                                std::shared_ptr<Tee> tee,
                                LeaseRef lease) {
    JSValue iterable = JS_NewObjectClass(ctx, classes.translation);
    if (JS_IsException(iterable)) {
        return iterable;
    }
    auto state = std::make_unique<IterableState>();
    state->tee = std::move(tee);
    state->lease = std::move(lease);
    if (JS_SetOpaque(iterable, state.release()) < 0) {
        JS_FreeValue(ctx, iterable);
        return JS_ThrowInternalError(ctx, "cannot attach translation");
    }
    return iterable;
}

}  // namespace js
}  // namespace rime
