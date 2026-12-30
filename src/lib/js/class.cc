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
    // Ids come from a counter owned by one runtime, so the caller's id is
    // cleared first: a second runtime in the same process would otherwise
    // inherit an id the first one has already handed out to its own classes.
    JSRuntime* runtime = JS_GetRuntime(ctx);
    *class_id = 0;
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
        // Takes ownership of the function and the atom, even when it fails.
        // Methods are non-enumerable, as on a built-in prototype.
        if (JS_DefinePropertyValue(
                ctx, prototype, JS_NewAtom(ctx, method.name), function,
                JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE) < 0) {
            JS_FreeValue(ctx, prototype);
            ThrowPending(ctx);
        }
    }
    // Takes ownership of the prototype.
    JS_SetClassProto(ctx, *class_id, prototype);
}

void SetClassParent(JSContext* ctx, JSClassID child_id, JSClassID parent_id) {
    JSValue child = JS_GetClassProto(ctx, child_id);
    if (JS_IsException(child)) {
        ThrowPending(ctx);
    }
    JSValue parent = JS_GetClassProto(ctx, parent_id);
    if (JS_IsException(parent)) {
        JS_FreeValue(ctx, child);
        ThrowPending(ctx);
    }
    const int status = JS_SetPrototype(ctx, child, parent);
    JS_FreeValue(ctx, child);
    JS_FreeValue(ctx, parent);
    if (status < 0) {
        ThrowPending(ctx);
    }
}

JSValue WrapNative(JSContext* ctx, JSClassID class_id, void* pointer) {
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

void* UnwrapNative(JSContext* ctx, JSValueConst value, JSClassID class_id) {
    void* pointer = JS_GetOpaque2(ctx, value, class_id);
    if (!pointer) {
        ThrowPending(ctx);
    }
    return pointer;
}

void* ThisPointer(JSContext* ctx, JSValueConst this_value, JSClassID class_id) {
    return UnwrapNative(ctx, this_value, class_id);
}

void DefineGetters(JSContext* ctx,
                   JSClassID class_id,
                   const Getter* getters,
                   size_t getter_count) {
    JSValue prototype = JS_GetClassProto(ctx, class_id);
    if (JS_IsException(prototype)) {
        ThrowPending(ctx);
    }
    for (size_t i = 0; i < getter_count; ++i) {
        const Getter& getter = getters[i];
        JSValue function =
            JS_NewCFunction(ctx, getter.function, getter.name, 0);
        if (JS_IsException(function)) {
            JS_FreeValue(ctx, prototype);
            ThrowPending(ctx);
        }
        // Takes ownership of the function and the atom, even on failure.
        // Non-enumerable: the fields are readable, but a view has no
        // enumerable surface of its own.
        if (JS_DefinePropertyGetSet(ctx, prototype,
                                    JS_NewAtom(ctx, getter.name), function,
                                    JS_UNDEFINED, 0) < 0) {
            JS_FreeValue(ctx, prototype);
            ThrowPending(ctx);
        }
    }
    JS_FreeValue(ctx, prototype);
}

void DefineAccessors(JSContext* ctx,
                     JSClassID class_id,
                     const Accessor* accessors,
                     size_t accessor_count) {
    JSValue prototype = JS_GetClassProto(ctx, class_id);
    if (JS_IsException(prototype)) {
        ThrowPending(ctx);
    }
    for (size_t i = 0; i < accessor_count; ++i) {
        const Accessor& accessor = accessors[i];
        JSValue getter =
            JS_NewCFunction(ctx, accessor.getter, accessor.name, 0);
        if (JS_IsException(getter)) {
            JS_FreeValue(ctx, prototype);
            ThrowPending(ctx);
        }
        JSValue setter = JS_UNDEFINED;
        if (accessor.setter) {
            setter = JS_NewCFunction(ctx, accessor.setter, accessor.name, 1);
            if (JS_IsException(setter)) {
                JS_FreeValue(ctx, getter);
                JS_FreeValue(ctx, prototype);
                ThrowPending(ctx);
            }
        }
        if (JS_DefinePropertyGetSet(ctx, prototype,
                                    JS_NewAtom(ctx, accessor.name), getter,
                                    setter, 0) < 0) {
            JS_FreeValue(ctx, prototype);
            ThrowPending(ctx);
        }
    }
    JS_FreeValue(ctx, prototype);
}

void Freeze(JSContext* ctx, JSValueConst object) {
    if (JS_FreezeObject(ctx, object) < 0) {
        ThrowPending(ctx);
    }
}

}  // namespace js
}  // namespace rime
