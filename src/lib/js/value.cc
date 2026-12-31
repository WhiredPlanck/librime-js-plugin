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

// Reads a property without leaving an exception behind. An error's name and
// message can be accessors if the script replaced them, so this is best
// effort rather than a reason to lose the original failure.
bool ReadText(JSContext* ctx,
              JSValueConst object,
              const char* name,
              std::string* text) {
    JSValue value = JS_GetPropertyStr(ctx, object, name);
    if (JS_IsException(value)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return false;
    }
    if (!JS_IsString(value)) {
        JS_FreeValue(ctx, value);
        return false;
    }
    *text = Describe(ctx, value);
    JS_FreeValue(ctx, value);
    return true;
}

ErrorKind KindOf(JSContext* ctx, JSValueConst error) {
    if (!JS_IsError(error)) {
        return ErrorKind::error;
    }
    std::string name;
    if (!ReadText(ctx, error, "name", &name)) {
        return ErrorKind::error;
    }
    if (name == "TypeError") {
        return ErrorKind::type;
    }
    if (name == "RangeError") {
        return ErrorKind::range;
    }
    if (name == "InternalError") {
        return ErrorKind::internal;
    }
    return ErrorKind::error;
}

std::string MessageOf(JSContext* ctx, JSValueConst error) {
    std::string message;
    if (JS_IsError(error) && ReadText(ctx, error, "message", &message)) {
        return message;
    }
    return Describe(ctx, error);
}

std::string StripKindPrefix(ErrorKind kind, std::string message) {
    const char* prefix = "";
    switch (kind) {
        case ErrorKind::type:
            prefix = "TypeError: ";
            break;
        case ErrorKind::range:
            prefix = "RangeError: ";
            break;
        case ErrorKind::internal:
            prefix = "InternalError: ";
            break;
        case ErrorKind::error:
            return message;
    }
    const std::string marker(prefix);
    if (message.compare(0, marker.size(), marker) == 0) {
        message.erase(0, marker.size());
    }
    return message;
}

JSValue NewError(JSContext* ctx, ErrorKind kind, const std::string& message) {
    if (kind == ErrorKind::error) {
        JSValue error = JS_NewError(ctx);
        if (JS_IsException(error)) {
            return error;
        }
        JS_SetPropertyStr(ctx, error, "message",
                          JS_NewString(ctx, message.c_str()));
        return error;
    }
    const char* name = "TypeError";
    switch (kind) {
        case ErrorKind::range:
            name = "RangeError";
            break;
        case ErrorKind::internal:
            name = "InternalError";
            break;
        case ErrorKind::type:
        case ErrorKind::error:
            break;
    }
    // Construct with the public constructor so `instanceof` keeps working.
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue constructor = JS_GetPropertyStr(ctx, global, name);
    JS_FreeValue(ctx, global);
    if (JS_IsException(constructor)) {
        return constructor;
    }
    JSValue argument = JS_NewString(ctx, message.c_str());
    if (JS_IsException(argument)) {
        JS_FreeValue(ctx, constructor);
        return argument;
    }
    JSValue error = JS_CallConstructor(ctx, constructor, 1, &argument);
    JS_FreeValue(ctx, argument);
    JS_FreeValue(ctx, constructor);
    return error;
}

}  // namespace

void ThrowPending(JSContext* ctx) {
    JSValue error = JS_GetException(ctx);
    const ErrorKind kind = KindOf(ctx, error);
    std::string message = MessageOf(ctx, error);
    std::string stack;
    if (JS_IsError(error)) {
        ReadText(ctx, error, "stack", &stack);
    }
    JS_FreeValue(ctx, error);
    throw Exception(std::move(message), std::move(stack), kind);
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
                 JSAtom name,
                 JSValue value) {
    // JS_SetProperty takes ownership only when it succeeds.
    JSValue copy = JS_DupValue(ctx, value);
    if (JS_SetProperty(ctx, object, name, copy) < 0) {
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
    const std::string message = StripKindPrefix(error.kind(), error.what());
    JSValue value = NewError(ctx, error.kind(), message);
    if (JS_IsException(value)) {
        return value;
    }
    if (!error.stack().empty()) {
        if (JS_SetPropertyStr(ctx, value, "stack",
                              JS_NewString(ctx, error.stack().c_str())) < 0) {
            JS_FreeValue(ctx, value);
            return JS_ThrowInternalError(ctx, "cannot attach a script stack");
        }
    }
    return JS_Throw(ctx, value);
}

}  // namespace js
}  // namespace rime
