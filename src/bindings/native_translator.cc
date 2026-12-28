#include "bindings/native_translator.h"

#include <rime/candidate.h>
#include <rime/context.h>
#include <rime/engine.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/ticket.h>
#include <rime/translation.h>
#include <rime/translator.h>

#include "bindings/candidate_view.h"
#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "bindings/segment_view.h"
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
};

Native Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<Native>(ctx, this_value,
                                Bindings(ctx).native_translator, "translator");
}

// Pulls the translation eagerly so every candidate can outlive the query. A
// filter only needs the head of a translation, so the limit keeps a generative
// translator from running away.
JSValue Query(JSContext* ctx,
              JSValueConst self,
              int argc,
              JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "query requires an input");
        }
        const std::string input = ToString(ctx, argv[0]);
        const Segment* segment = nullptr;
        if (argc > 1 && !JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) {
            segment = LiveSegment(ctx, argv[1]);
        }
        Segment fallback;
        if (!segment) {
            fallback.start = 0;
            fallback.end = static_cast<int>(input.size());
            segment = &fallback;
        }
        int limit = 1000;
        if (argc > 2 && JS_IsNumber(argv[2])) {
            limit = ToInt32(ctx, argv[2]);
        }
        const Native native = Self(ctx, self);
        if (!native.engine || !native.engine->context()) {
            throw Exception("the translator has no engine context", "");
        }
        Context* context = native.engine->context();
        const std::string composition_input = context->input();
        JSValue result = JS_NewArray(ctx);
        uint32_t length = 0;
        an<Translation> translation = native.translator->Query(input, *segment);
        for (; translation && !translation->exhausted() && length < limit;
             translation->Next()) {
            if (const auto candidate = translation->Peek()) {
                JSValue view =
                    CandidateToView(ctx, Bindings(ctx).candidate_view,
                                    candidate, LeaseRef(), composition_input)
                        .release();
                if (JS_IsException(view)) {
                    JS_FreeValue(ctx, view);
                    JS_FreeValue(ctx, result);
                    return JS_EXCEPTION;
                }
                JS_SetPropertyUint32(ctx, result, length++, view);
            }
        }
        return result;
    });
}

}  // namespace

void RegisterNativeTranslator(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"query", Query, 3},
    };
    DefineClass(ctx, "Translator", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyHandle<Native>);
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
        Native native{std::move(translator), engine};
        return WrapHandle(ctx, classes.native_translator, std::move(native),
                          Runtime::From(ctx)->calls().FrameLease(),
                          "translator")
            .release();
    } catch (const std::exception& error) {
        throw Exception(error.what(), "");
    }
}

}  // namespace js
}  // namespace rime
