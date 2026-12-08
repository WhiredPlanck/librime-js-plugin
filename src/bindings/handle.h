#pragma once

#include <quickjs.h>

#include <string>
#include <utility>

#include "lib/js/class.h"
#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

// What a wrapper carries: the wrapped value and the lease that keeps it
// usable. The class finalizer owns this struct, and the value itself is owned
// by whatever handed it out.
template <class T>
struct Handle {
    T value;
    LeaseRef lease;
    std::string name;
};

template <class T>
void DestroyHandle(JSRuntime* /*runtime*/, JSValue value) {
    delete static_cast<Handle<T>*>(JS_GetOpaque(value, JS_GetClassID(value)));
}

template <class T>
Value WrapHandle(JSContext* ctx,
                 JSClassID class_id,
                 T value,
                 LeaseRef lease,
                 const char* name) {
    Value object(ctx, JS_NewObjectClass(ctx, class_id));
    CheckResult(ctx, object.get());
    auto* handle = new Handle<T>{std::move(value), std::move(lease), name};
    if (JS_SetOpaque(object.get(), handle) < 0) {
        delete handle;
        throw Exception("cannot attach " + std::string(name), "");
    }
    return object;
}

template <class T>
T UnwrapHandle(JSContext* ctx,
               JSValueConst this_value,
               JSClassID class_id,
               const char* name) {
    auto* handle =
        static_cast<Handle<T>*>(JS_GetOpaque2(ctx, this_value, class_id));
    if (!handle) {
        ThrowPending(ctx);
    }
    if (!handle->lease.alive()) {
        throw Exception(std::string(name) +
                            " is no longer live; it belonged to a component "
                            "that has been destroyed",
                        "");
    }
    return handle->value;
}

}  // namespace js
}  // namespace rime
