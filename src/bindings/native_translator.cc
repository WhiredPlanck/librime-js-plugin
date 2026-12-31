#include "bindings/native_translator.h"

#include <rime/candidate.h>
#include <rime/context.h>
#include <rime/engine.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/ticket.h>
#include <rime/translation.h>
#include <rime/translator.h>

#include <cmath>
#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "bindings/candidate_view.h"
#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "bindings/segment_view.h"
#include "lib/js/atoms.h"
#include "lib/js/class.h"
#include "lib/js/lease.h"
#include "lib/js/runtime.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

// The translator's candidates use byte offsets into the engine's composition
// input, not into the query string, so the handle also keeps the engine.
struct Native {
    an<Translator> translator;
    Engine* engine = nullptr;
    // The component lease, copied for iterators so a lazy query does not
    // outlive the translator that owns raw pointers into its components.
    LeaseRef lease;
};

constexpr uint32_t kDefaultQueryLimit = 1000;
// A query materialises candidates eagerly; keep a script from forcing an
// unbounded snapshot with a wrapped or huge numeric limit.
constexpr uint32_t kMaxQueryLimit = 100000;

bool ReadQueryLimit(JSContext* ctx,
                    int argc,
                    JSValueConst* argv,
                    const char* method,
                    bool default_has_limit,
                    uint32_t default_limit,
                    uint32_t* limit,
                    bool* has_limit) {
    *limit = default_limit;
    *has_limit = default_has_limit;
    if (argc <= 2 || JS_IsUndefined(argv[2]) || JS_IsNull(argv[2])) {
        return true;
    }
    if (!JS_IsNumber(argv[2])) {
        JS_ThrowTypeError(ctx, "%s limit must be a non-negative integer",
                          method);
        return false;
    }
    double value = 0.0;
    if (JS_ToFloat64(ctx, &value, argv[2]) < 0) {
        return false;
    }
    if (!std::isfinite(value) || std::floor(value) != value || value < 0 ||
        value > kMaxQueryLimit) {
        JS_ThrowRangeError(ctx, "%s limit must be an integer between 0 and %u",
                           method, kMaxQueryLimit);
        return false;
    }
    *limit = static_cast<uint32_t>(value);
    *has_limit = true;
    return true;
}

Native Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<Native>(ctx, this_value,
                                Bindings(ctx).native_translator, "translator");
}

struct QueryTarget {
    QueryOrigin origin;
    Segment fallback;
    const Segment* segment = nullptr;
};

// Reads the input and live segment shared by query() and iterate(). Returns
// false after throwing when the input is missing.
bool ReadQueryTarget(JSContext* ctx,
                     int argc,
                     JSValueConst* argv,
                     const char* method,
                     QueryTarget* target) {
    if (argc < 1) {
        JS_ThrowTypeError(ctx, "%s requires an input", method);
        return false;
    }
    target->origin = {};
    target->origin.input = ToString(ctx, argv[0]);
    target->segment = nullptr;
    if (argc > 1 && !JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) {
        target->segment = LiveSegment(ctx, argv[1]);
    }
    if (!target->segment) {
        target->fallback.start = 0;
        target->fallback.end = static_cast<int>(target->origin.input.size());
        target->segment = &target->fallback;
    }
    target->origin.segment_start = static_cast<size_t>(target->segment->start);
    return true;
}

// State behind one lazy native query. A rime Translation is single-pass, and
// its concrete implementations keep raw pointers to the translator that made
// it, so `native` is retained until the iterator is closed.
struct QueryIterator {
    Native native;
    an<Translation> translation;
    QueryOrigin origin;
    SharedInput composition_input;
    uint32_t emitted = 0;
    uint32_t limit = 0;
    bool has_limit = false;
    bool started = false;
    bool done = false;
};

void CloseIterator(QueryIterator* iterator) {
    iterator->done = true;
    // Drop the translation before the translator: a Translation may still
    // refer to the translator in its destructor.
    iterator->translation.reset();
    iterator->native.translator.reset();
}

void DestroyIterator(JSRuntime* runtime, JSValue object) {
    delete static_cast<QueryIterator*>(
        JS_GetOpaque(object, Bindings(runtime).native_translator_iterator));
}

// Returns null after JS_GetOpaque2 has thrown.
QueryIterator* IteratorSelf(JSContext* ctx, JSValueConst this_value) {
    return static_cast<QueryIterator*>(JS_GetOpaque2(
        ctx, this_value, Bindings(ctx).native_translator_iterator));
}

JSValue Done(JSContext* ctx) {
    Value result = NewObject(ctx);
    SetProperty(ctx, result.get(), AtomsOf(ctx).done, NewBool(ctx, true).get());
    return result.release();
}

an<Translation> StartTranslation(const Native& native,
                                 const std::string& input,
                                 const Segment* segment,
                                 SharedInput* composition_input) {
    if (!native.engine || !native.engine->context()) {
        throw Exception("the translator has no engine context", "");
    }
    *composition_input = MakeSharedInput(native.engine->context()->input());
    return native.translator->Query(input, *segment);
}

Value CandidateViewFromQuery(JSContext* ctx,
                             const QueryOrigin& origin,
                             const SharedInput& composition_input,
                             const an<Candidate>& candidate) {
    return CandidateToView(ctx, Bindings(ctx).candidate_view, candidate,
                           LeaseRef(), composition_input,
                           QueryRangeFor(candidate, origin));
}

// Pulls the translation eagerly so every candidate can outlive the query. A
// filter only needs the head of a translation, so the limit keeps a generative
// translator from running away.
JSValue Query(JSContext* ctx,
              JSValueConst self,
              int argc,
              JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        QueryTarget target;
        if (!ReadQueryTarget(ctx, argc, argv, "query", &target)) {
            return JS_EXCEPTION;
        }
        uint32_t limit = kDefaultQueryLimit;
        bool has_limit = true;
        if (!ReadQueryLimit(ctx, argc, argv, "query", true, kDefaultQueryLimit,
                            &limit, &has_limit)) {
            return JS_EXCEPTION;
        }
        const Native native = Self(ctx, self);
        if (has_limit && limit == 0) {
            return JS_NewArray(ctx);
        }
        SharedInput composition_input;
        std::vector<JSValue> candidate_views;
        candidate_views.reserve(std::min(limit, kDefaultQueryLimit));
        an<Translation> translation = StartTranslation(
            native, target.origin.input, target.segment, &composition_input);
        for (; translation && !translation->exhausted() &&
               (!has_limit || candidate_views.size() < limit);
             translation->Next()) {
            if (const auto candidate = translation->Peek()) {
                JSValue view =
                    CandidateViewFromQuery(ctx, target.origin,
                                           composition_input, candidate)
                        .release();
                if (JS_IsException(view)) {
                    JS_FreeValue(ctx, view);
                    for (JSValue stored : candidate_views) {
                        JS_FreeValue(ctx, stored);
                    }
                    return JS_EXCEPTION;
                }
                candidate_views.push_back(view);
            }
        }
        // JS_NewArrayFrom takes ownership of the views, including on failure.
        return JS_NewArrayFrom(ctx, static_cast<int>(candidate_views.size()),
                               candidate_views.data());
    });
}

// Starts a query now, while the live segment is valid, and exposes its
// candidates one at a time through the iterator protocol.
JSValue Iterate(JSContext* ctx,
                JSValueConst self,
                int argc,
                JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        QueryTarget target;
        if (!ReadQueryTarget(ctx, argc, argv, "iterate", &target)) {
            return JS_EXCEPTION;
        }
        uint32_t limit = 0;
        bool has_limit = false;
        if (!ReadQueryLimit(ctx, argc, argv, "iterate", false, 0, &limit,
                            &has_limit)) {
            return JS_EXCEPTION;
        }
        QueryIterator iterator;
        iterator.native = Self(ctx, self);
        iterator.has_limit = has_limit;
        iterator.limit = limit;
        iterator.origin = std::move(target.origin);
        if (iterator.has_limit && iterator.limit == 0) {
            CloseIterator(&iterator);
        } else {
            iterator.translation =
                StartTranslation(iterator.native, iterator.origin.input,
                                 target.segment, &iterator.composition_input);
        }

        JSValue object =
            JS_NewObjectClass(ctx, Bindings(ctx).native_translator_iterator);
        if (JS_IsException(object)) {
            return object;
        }
        auto* state = new QueryIterator(std::move(iterator));
        if (JS_SetOpaque(object, state) < 0) {
            delete state;
            JS_FreeValue(ctx, object);
            return JS_ThrowInternalError(ctx, "cannot attach iterator state");
        }
        return object;
    });
}

an<Candidate> PullCandidate(QueryIterator* iterator) {
    for (;;) {
        if (iterator->has_limit && iterator->emitted >= iterator->limit) {
            CloseIterator(iterator);
            return nullptr;
        }
        if (!iterator->translation) {
            CloseIterator(iterator);
            return nullptr;
        }
        // A rime translation starts at Peek(); Next() advances it. Only
        // advance when the consumer asks for another candidate.
        if (iterator->started) {
            iterator->translation->Next();
        } else {
            iterator->started = true;
        }
        if (iterator->translation->exhausted()) {
            CloseIterator(iterator);
            return nullptr;
        }
        const an<Candidate> candidate = iterator->translation->Peek();
        if (candidate) {
            ++iterator->emitted;
            return candidate;
        }
    }
}

JSValue Next(JSContext* ctx,
             JSValueConst self,
             int /*argc*/,
             JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        QueryIterator* iterator = IteratorSelf(ctx, self);
        if (!iterator) {
            return JS_EXCEPTION;
        }
        if (iterator->done) {
            return Done(ctx);
        }
        if (!iterator->native.lease.alive()) {
            CloseIterator(iterator);
            throw Exception(
                "translator is no longer live; it belonged to a component "
                "that has been destroyed",
                "");
        }
        const an<Candidate> candidate = PullCandidate(iterator);
        if (!candidate) {
            return Done(ctx);
        }
        const Atoms& atoms = AtomsOf(ctx);
        Value result = NewObject(ctx);
        SetProperty(ctx, result.get(), atoms.done, NewBool(ctx, false).get());
        SetProperty(
            ctx, result.get(), atoms.value,
            CandidateViewFromQuery(ctx, iterator->origin,
                                   iterator->composition_input, candidate)
                .get());
        return result.release();
    });
}

JSValue Return(JSContext* ctx,
               JSValueConst self,
               int /*argc*/,
               JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        QueryIterator* iterator = IteratorSelf(ctx, self);
        if (!iterator) {
            return JS_EXCEPTION;
        }
        CloseIterator(iterator);
        return Done(ctx);
    });
}

JSValue SymbolIterator(JSContext* ctx,
                       JSValueConst self,
                       int /*argc*/,
                       JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        if (!IteratorSelf(ctx, self)) {
            return JS_EXCEPTION;
        }
        return JS_DupValue(ctx, self);
    });
}

}  // namespace

void RegisterNativeTranslator(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"query", Query, 3},
        {"iterate", Iterate, 3},
    };
    DefineClass(ctx, "Translator", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyHandle<Native>);
}

void RegisterNativeTranslatorIterator(JSContext* ctx,
                                      JSAtom iterator_atom,
                                      Classes* classes) {
    static const Method kMethods[] = {
        {"next", Next, 0},
        {"return", Return, 0},
    };
    DefineClass(ctx, "TranslatorIterator", &classes->native_translator_iterator,
                kMethods, sizeof(kMethods) / sizeof(kMethods[0]),
                DestroyIterator);

    // The iterator is iterable itself, so `for (const candidate of
    // table.iterate(...))` works as it does on a generator.
    JSValue prototype =
        JS_GetClassProto(ctx, classes->native_translator_iterator);
    if (JS_IsException(prototype)) {
        ThrowPending(ctx);
    }
    JSValue start =
        JS_NewCFunction(ctx, SymbolIterator, "[Symbol.iterator]", 0);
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

JSValue MakeNativeTranslator(JSContext* ctx,
                             const Classes& classes,
                             Engine* engine,
                             const std::string& name,
                             const std::string& name_space) {
    try {
        auto* component = Translator::Require(name);
        if (!component) {
            throw Exception("unknown translator '" + name + "'", "");
        }
        if (!engine->schema()) {
            throw Exception("the engine has no schema", "");
        }
        Ticket ticket;
        ticket.engine = engine;
        ticket.schema = engine->schema();
        ticket.name_space = name_space;
        ticket.klass = name;
        an<Translator> translator(component->Create(ticket));
        if (!translator) {
            throw Exception("cannot create the translator '" + name + "'", "");
        }
        LeaseRef lease = Runtime::From(ctx)->calls().FrameLease();
        Native native{std::move(translator), engine, lease};
        return WrapHandle(ctx, classes.native_translator, std::move(native),
                          std::move(lease), "translator")
            .release();
    } catch (const std::exception& error) {
        throw Exception(error.what(), "");
    }
}

}  // namespace js
}  // namespace rime
