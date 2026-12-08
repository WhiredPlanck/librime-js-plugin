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

// One accessor on a prototype. The setter is left out: a view is read-only,
// and assigning to a getter without one throws in strict mode.
struct Getter {
    const char* name;
    JSCFunction* function;
};

// Registers a JS class whose objects carry a C++ pointer as opaque. What owns
// that pointer is the class's finalizer, not this helper. Assigns a fresh
// class id for this runtime.
void DefineClass(JSContext* ctx,
                 const char* name,
                 JSClassID* class_id,
                 const Method* methods,
                 size_t method_count,
                 JSClassFinalizer* finalizer = nullptr);

// Attaches a pointer to a new object of the class.
JSValue WrapNative(JSContext* ctx, JSClassID class_id, void* pointer);

// Reads the pointer back, throwing a TypeError when the value is not an
// instance of the class.
void* UnwrapNative(JSContext* ctx, JSValueConst value, JSClassID class_id);

// Same as UnwrapNative, for the `this` value of a method.
void* ThisPointer(JSContext* ctx, JSValueConst this_value, JSClassID class_id);

// Installs accessors on the prototype DefineClass already created.
void DefineGetters(JSContext* ctx,
                   JSClassID class_id,
                   const Getter* getters,
                   size_t getter_count);

// Freezes an object so no property can be added or replaced.
void Freeze(JSContext* ctx, JSValueConst object);

}  // namespace js
}  // namespace rime
