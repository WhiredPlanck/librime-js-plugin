#include "lib/js/class.h"

#include "lib/js/value.h"

namespace rime {
namespace js {

void DefineClass(JSContext* ctx,
                 const char* name,
                 JSClassID* class_id,
                 const Method* methods,
                 size_t method_count,
                 JSClassFinalizer* finalizer) {
    JSRuntime* runtime = JS_GetRuntime(ctx);
    JS_NewClassID(runtime, class_id);

    JSClassDef definition = {};
    definition.class_name = name;
    definition.finalizer = finalizer;
    if (JS_NewClass(runtime, *class_id, &definition) < 0) {
        ThrowPending(ctx);
    }

    JSValue prototype = JS_NewObject(ctx);
    if (JS_IsException(prototype)) {
        ThrowPending(ctx);
    }
    for (size_t i = 0; i < method_count; ++i) {
        const Method& method = methods[i];
        JSValue function =
            JS_NewCFunction(ctx, method.function, method.name, method.length);
        if (JS_IsException(function)) {
            JS_FreeValue(ctx, prototype);
            ThrowPending(ctx);
        }
        // Takes ownership of the function, even when it fails.
        if (JS_SetPropertyStr(ctx, prototype, method.name, function) < 0) {
            JS_FreeValue(ctx, prototype);
            ThrowPending(ctx);
        }
    }
    // Takes ownership of the prototype.
    JS_SetClassProto(ctx, *class_id, prototype);
}

JSValue WrapBorrowed(JSContext* ctx, JSClassID class_id, void* pointer) {
    JSValue object = JS_NewObjectClass(ctx, class_id);
    if (JS_IsException(object)) {
        return object;
    }
    if (JS_SetOpaque(object, pointer) < 0) {
        JS_FreeValue(ctx, object);
        return JS_ThrowInternalError(ctx, "cannot attach native pointer");
    }
    return object;
}

void* UnwrapBorrowed(JSContext* ctx, JSValueConst value, JSClassID class_id) {
    void* pointer = JS_GetOpaque2(ctx, value, class_id);
    if (!pointer) {
        ThrowPending(ctx);
    }
    return pointer;
}

void* ThisPointer(JSContext* ctx, JSValueConst this_value, JSClassID class_id) {
    return UnwrapBorrowed(ctx, this_value, class_id);
}

}  // namespace js
}  // namespace rime
