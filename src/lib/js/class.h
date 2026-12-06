#pragma once

#include <quickjs.h>

#include <cstddef>

namespace rime {
namespace js {

// One method on a prototype. `length` is the arity scripts see.
struct Method {
    const char* name;
    JSCFunction* function;
    int length;
};

// Registers a JS class whose objects carry a borrowed C++ pointer as opaque.
// The pointer is never freed by JS: the wrapped object outlives its wrapper.
void DefineClass(JSContext* ctx,
                 const char* name,
                 JSClassID* class_id,
                 const Method* methods,
                 size_t method_count,
                 JSClassFinalizer* finalizer = nullptr);

// Wraps a borrowed pointer. Consecutive calls on the same pointer create
// independent JS objects.
JSValue WrapBorrowed(JSContext* ctx, JSClassID class_id, void* pointer);

// Unwraps the pointer, throwing a TypeError when the value is not an instance
// of the class.
void* UnwrapBorrowed(JSContext* ctx, JSValueConst value, JSClassID class_id);

// Same as UnwrapBorrowed, for the `this` value of a method.
void* ThisPointer(JSContext* ctx, JSValueConst this_value, JSClassID class_id);

}  // namespace js
}  // namespace rime
