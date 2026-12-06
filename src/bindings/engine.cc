#include "bindings/rime_module.h"

#include <rime/engine.h>
#include <rime/key_event.h>

#include "lib/js/class.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

// Set once per registration; see the note on Classes.
JSClassID g_class_id = 0;

Engine* Self(JSContext* ctx, JSValueConst this_value) {
    return static_cast<Engine*>(ThisPointer(ctx, this_value, g_class_id));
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

}  // namespace

void RegisterEngine(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"commitText", CommitText, 1},
        {"processKey", ProcessKey, 1},
    };
    DefineClass(ctx, "Engine", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]));
    g_class_id = *class_id;
}

JSValue MakeEngine(JSContext* ctx, const Classes& classes, Engine* engine) {
    if (!engine) {
        return JS_NULL;
    }
    Value object(ctx, WrapBorrowed(ctx, classes.engine, engine));
    CheckResult(ctx, object.get());
    Value context_value(ctx, MakeContext(ctx, classes, engine->context()));
    SetProperty(ctx, object.get(), "context", context_value.get());
    Value schema_value(ctx, MakeSchema(ctx, classes, engine->schema()));
    SetProperty(ctx, object.get(), "schema", schema_value.get());
    return object.release();
}

}  // namespace js
}  // namespace rime
