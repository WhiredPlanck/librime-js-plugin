#include "lib/js/value.h"

namespace rime {
namespace js {

namespace {

// Best-effort rendering of a value for an error message; never throws.
std::string Describe(JSContext* ctx, JSValueConst value) {
    size_t length = 0;
    const char* text = JS_ToCStringLen(ctx, &length, value);
    if (!text) {
        JS_GetException(ctx);  // clear whatever the conversion threw
        return "<unprintable>";
    }
    std::string result(text, length);
    JS_FreeCString(ctx, text);
    return result;
}

}  // namespace

void ThrowPending(JSContext* ctx) {
    JSValue error = JS_GetException(ctx);
    std::string message = Describe(ctx, error);
    std::string stack;
    if (JS_IsError(error)) {
        JSValue frames = JS_GetPropertyStr(ctx, error, "stack");
        if (JS_IsException(frames)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
        } else if (!JS_IsUndefined(frames)) {
            stack = Describe(ctx, frames);
        }
        JS_FreeValue(ctx, frames);
    }
    JS_FreeValue(ctx, error);
    throw Exception(std::move(message), std::move(stack));
}

void CheckResult(JSContext* ctx, JSValueConst value) {
    if (JS_IsException(value)) {
        ThrowPending(ctx);
    }
}

std::string ToString(JSContext* ctx, JSValueConst value) {
    size_t length = 0;
    const char* text = JS_ToCStringLen(ctx, &length, value);
    if (!text) {
        ThrowPending(ctx);
    }
    std::string result(text, length);
    JS_FreeCString(ctx, text);
    return result;
}

double ToDouble(JSContext* ctx, JSValueConst value) {
    double number = 0;
    if (JS_ToFloat64(ctx, &number, value) < 0) {
        ThrowPending(ctx);
    }
    return number;
}

int32_t ToInt32(JSContext* ctx, JSValueConst value) {
    int32_t number = 0;
    if (JS_ToInt32(ctx, &number, value) < 0) {
        ThrowPending(ctx);
    }
    return number;
}

bool ToBool(JSContext* ctx, JSValueConst value) {
    int result = JS_ToBool(ctx, value);
    if (result < 0) {
        ThrowPending(ctx);
    }
    return result != 0;
}

Value NewObject(JSContext* ctx) {
    JSValue value = JS_NewObject(ctx);
    if (JS_IsException(value)) {
        ThrowPending(ctx);
    }
    return Value(ctx, value);
}

Value NewNullObject(JSContext* ctx) {
    JSValue value = JS_NewObjectProto(ctx, JS_NULL);
    if (JS_IsException(value)) {
        ThrowPending(ctx);
    }
    return Value(ctx, value);
}

Value NewArray(JSContext* ctx) {
    JSValue value = JS_NewArray(ctx);
    if (JS_IsException(value)) {
        ThrowPending(ctx);
    }
    return Value(ctx, value);
}

Value NewString(JSContext* ctx, const std::string& text) {
    JSValue value = JS_NewStringLen(ctx, text.c_str(), text.size());
    if (JS_IsException(value)) {
        ThrowPending(ctx);
    }
    return Value(ctx, value);
}

Value NewNumber(JSContext* ctx, double number) {
    return Value(ctx, JS_NewFloat64(ctx, number));
}

Value NewBool(JSContext* ctx, bool flag) {
    return Value(ctx, JS_NewBool(ctx, flag));
}

Value GetProperty(JSContext* ctx, JSValueConst object, const char* name) {
    JSValue value = JS_GetPropertyStr(ctx, object, name);
    if (JS_IsException(value)) {
        ThrowPending(ctx);
    }
    return Value(ctx, value);
}

Value GetProperty(JSContext* ctx, JSValueConst object, JSAtom name) {
    JSValue value = JS_GetProperty(ctx, object, name);
    if (JS_IsException(value)) {
        ThrowPending(ctx);
    }
    return Value(ctx, value);
}

Value GetElement(JSContext* ctx, JSValueConst object, uint32_t index) {
    JSValue value = JS_GetPropertyUint32(ctx, object, index);
    if (JS_IsException(value)) {
        ThrowPending(ctx);
    }
    return Value(ctx, value);
}

size_t GetSizeProperty(JSContext* ctx,
                       JSValueConst object,
                       const char* name,
                       size_t fallback) {
    Value value = GetProperty(ctx, object, name);
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return fallback;
    }
    const int32_t number = ToInt32(ctx, value.get());
    return number < 0 ? fallback : static_cast<size_t>(number);
}

void SetProperty(JSContext* ctx,
                 JSValueConst object,
                 const char* name,
                 JSValue value) {
    // JS_SetPropertyStr takes ownership only when it succeeds.
    JSValue copy = JS_DupValue(ctx, value);
    if (JS_SetPropertyStr(ctx, object, name, copy) < 0) {
        ThrowPending(ctx);
    }
}

void SetProperty(JSContext* ctx,
                 JSValueConst object,
                 const std::string& name,
                 JSValue value) {
    JSAtom atom = JS_NewAtomLen(ctx, name.c_str(), name.size());
    if (atom == JS_ATOM_NULL) {
        ThrowPending(ctx);
    }
    // JS_SetProperty takes ownership only when it succeeds.
    JSValue copy = JS_DupValue(ctx, value);
    if (JS_SetProperty(ctx, object, atom, copy) < 0) {
        JS_FreeAtom(ctx, atom);
        ThrowPending(ctx);
    }
    JS_FreeAtom(ctx, atom);
}

void SetElement(JSContext* ctx,
                JSValueConst object,
                uint32_t index,
                JSValue value) {
    JSValue copy = JS_DupValue(ctx, value);
    if (JS_SetPropertyUint32(ctx, object, index, copy) < 0) {
        ThrowPending(ctx);
    }
}

Value Call(JSContext* ctx,
           JSValueConst function,
           JSValueConst this_object,
           int argc,
           JSValueConst* argv) {
    JSValue result = JS_Call(ctx, function, this_object, argc, argv);
    if (JS_IsException(result)) {
        ThrowPending(ctx);
    }
    return Value(ctx, result);
}

JSValue Raise(JSContext* ctx, const Exception& error) {
    JSValue value = JS_NewError(ctx);
    if (JS_IsException(value)) {
        return value;
    }
    JS_SetPropertyStr(ctx, value, "message", JS_NewString(ctx, error.what()));
    if (!error.stack().empty()) {
        JS_SetPropertyStr(ctx, value, "stack",
                          JS_NewString(ctx, error.stack().c_str()));
    }
    return JS_Throw(ctx, value);
}

}  // namespace js
}  // namespace rime
