#include "bindings/rime_module.h"

#include <rime/engine.h>
#include <rime/key_event.h>

#include "bindings/native_processor.h"
#include "bindings/native_translator.h"
#include "compat/rime.h"

#include "bindings/handle.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

Engine* Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<Engine*>(ctx, this_value, Bindings(ctx).engine,
                                 "engine");
}

JSValue CommitText(JSContext* ctx,
                   JSValueConst self,
                   int argc,
                   JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "commitText requires text");
        }
        Self(ctx, self)->CommitText(ToString(ctx, argv[0]));
        return JS_UNDEFINED;
    });
}

JSValue TranslatorFactory(JSContext* ctx,
                          JSValueConst self,
                          int argc,
                          JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1 || !JS_IsString(argv[0])) {
            return JS_ThrowTypeError(ctx, "translator requires a name");
        }
        std::string name_space;
        if (argc > 1 && JS_IsObject(argv[1])) {
            const Value option = GetProperty(ctx, argv[1], "namespace");
            if (!JS_IsUndefined(option.get()) && !JS_IsNull(option.get())) {
                name_space = ToString(ctx, option.get());
            }
        }
        return MakeNativeTranslator(ctx, Bindings(ctx), Self(ctx, self),
                                    ToString(ctx, argv[0]), name_space);
    });
}

JSValue ApplySchema(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "applySchema requires a schema id");
        }
        compat::ApplySchema(Self(ctx, self), ToString(ctx, argv[0]));
        return JS_UNDEFINED;
    });
}

JSValue ProcessKey(JSContext* ctx,
                   JSValueConst self,
                   int argc,
                   JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "processKey requires a key");
        }
        const KeyEvent key(ToString(ctx, argv[0]));
        return JS_NewBool(ctx, Self(ctx, self)->ProcessKey(key));
    });
}

JSValue ProcessorFactory(JSContext* ctx,
                         JSValueConst self,
                         int argc,
                         JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1 || !JS_IsString(argv[0])) {
            return JS_ThrowTypeError(ctx, "processor requires a name");
        }
        std::string name_space;
        if (argc > 1 && JS_IsObject(argv[1])) {
            const Value option = GetProperty(ctx, argv[1], "namespace");
            if (!JS_IsUndefined(option.get()) && !JS_IsNull(option.get())) {
                name_space = ToString(ctx, option.get());
            }
        }
        return MakeNativeProcessor(ctx, Bindings(ctx), Self(ctx, self),
                                   ToString(ctx, argv[0]), name_space);
    });
}

}  // namespace

void RegisterEngine(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"applySchema", ApplySchema, 1},
        {"commitText", CommitText, 1},
        {"processKey", ProcessKey, 1},
        {"processor", ProcessorFactory, 2},
        {"translator", TranslatorFactory, 2},
    };
    DefineClass(ctx, "Engine", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyHandle<Engine*>);
}

JSValue MakeEngine(JSContext* ctx,
                   const Classes& classes,
                   Engine* engine,
                   Runtime* runtime,
                   LeaseRef lease) {
    if (!engine) {
        return JS_NULL;
    }
    Value object = WrapHandle(ctx, classes.engine, engine, lease, "engine");
    Value context_value(ctx, MakeContext(ctx, classes, engine, runtime, lease));
    SetProperty(ctx, object.get(), "context", context_value.get());
    Value schema_value(ctx, MakeSchema(ctx, classes, engine->schema(), lease));
    SetProperty(ctx, object.get(), "schema", schema_value.get());
    Value shared(ctx, runtime->SharedObject(engine));
    SetProperty(ctx, object.get(), "shared", shared.get());
    return object.release();
}

}  // namespace js
}  // namespace rime
