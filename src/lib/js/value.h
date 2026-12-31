#pragma once

#include <quickjs.h>

#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>

namespace rime {
namespace js {

// Owns a JSValue reference. Every value crossing the C++/JS boundary is held by
// one of these so the engine's reference counting stays balanced.
class Value {
public:
    Value() = default;
    // Adopts an owned reference.
    Value(JSContext* ctx, JSValue value) : ctx_(ctx), value_(value) {}

    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;

    Value(Value&& other) noexcept : ctx_(other.ctx_), value_(other.value_) {
        other.ctx_ = nullptr;
        other.value_ = JS_UNDEFINED;
    }

    Value& operator=(Value&& other) noexcept {
        if (this != &other) {
            Reset();
            ctx_ = other.ctx_;
            value_ = other.value_;
            other.ctx_ = nullptr;
            other.value_ = JS_UNDEFINED;
        }
        return *this;
    }

    ~Value() { Reset(); }

    void Reset() {
        if (!ctx_) {
            return;
        }
        JS_FreeValue(ctx_, value_);
        ctx_ = nullptr;
        value_ = JS_UNDEFINED;
    }

    // Takes a new reference on a borrowed value.
    static Value Borrow(JSContext* ctx, JSValueConst value) {
        return Value(ctx, JS_DupValue(ctx, value));
    }

    bool empty() const { return ctx_ == nullptr; }
    JSValue get() const { return value_; }
    JSValueConst borrow() const { return value_; }

    JSValue release() {
        JSValue value = value_;
        ctx_ = nullptr;
        value_ = JS_UNDEFINED;
        return value;
    }

private:
    JSContext* ctx_ = nullptr;
    JSValue value_ = JS_UNDEFINED;
};

// The JavaScript error class an exception becomes when it crosses back into
// the script. A C++ failure with no more specific kind is a plain Error.
enum class ErrorKind {
    error,
    type,
    range,
    internal,
};

// Carries a script error across the C++ boundary: the message the script threw
// plus the call frames quickjs recorded for it.
class Exception : public std::runtime_error {
public:
    Exception(std::string message,
              std::string stack,
              ErrorKind kind = ErrorKind::error)
        : std::runtime_error(std::move(message)),
          stack_(std::move(stack)),
          kind_(kind) {}

    const std::string& stack() const { return stack_; }
    ErrorKind kind() const { return kind_; }

private:
    std::string stack_;
    ErrorKind kind_;
};

// The script stack an Exception carries, or nothing for any other error. The
// host entry points catch std::exception so that nothing escapes into rime.
inline std::string ErrorStack(const std::exception& error) {
    const auto* script_error = dynamic_cast<const Exception*>(&error);
    return script_error ? script_error->stack() : std::string();
}

// Throws the pending exception of the context. Only valid while one is set.
[[noreturn]] void ThrowPending(JSContext* ctx);

// Throws the pending exception when the value is JS_EXCEPTION.
void CheckResult(JSContext* ctx, JSValueConst value);

// Conversions out of JS. Each throws instead of returning a half-converted
// value, so callers never have to check.
std::string ToString(JSContext* ctx, JSValueConst value);
double ToDouble(JSContext* ctx, JSValueConst value);
int32_t ToInt32(JSContext* ctx, JSValueConst value);
bool ToBool(JSContext* ctx, JSValueConst value);

// Construction and access helpers. Each throws instead of returning
// JS_EXCEPTION, so callers never have to check.
Value NewObject(JSContext* ctx);
// An object with no prototype, for maps whose keys come from a script: a key
// such as "__proto__" is then ordinary data instead of a mutation.
Value NewNullObject(JSContext* ctx);
Value NewArray(JSContext* ctx);
Value NewString(JSContext* ctx, const std::string& value);
Value NewNumber(JSContext* ctx, double value);
Value NewBool(JSContext* ctx, bool value);
Value GetProperty(JSContext* ctx, JSValueConst object, const char* name);
Value GetProperty(JSContext* ctx, JSValueConst object, JSAtom name);
Value GetElement(JSContext* ctx, JSValueConst object, uint32_t index);
// Reads an optional non-negative integer property. Absent, null or a negative
// number yields `fallback`.
size_t GetSizeProperty(JSContext* ctx,
                       JSValueConst object,
                       const char* name,
                       size_t fallback);
void SetProperty(JSContext* ctx,
                 JSValueConst object,
                 const char* name,
                 JSValue value);
void SetProperty(JSContext* ctx,
                 JSValueConst object,
                 JSAtom name,
                 JSValue value);
// For names that may contain a NUL byte, which the char* form would cut.
void SetProperty(JSContext* ctx,
                 JSValueConst object,
                 const std::string& name,
                 JSValue value);
void SetElement(JSContext* ctx,
                JSValueConst object,
                uint32_t index,
                JSValue value);
Value Call(JSContext* ctx,
           JSValueConst function,
           JSValueConst this_object,
           int argc,
           JSValueConst* argv);

// Turns a C++ error into a pending JS exception, preserving the message and
// the script stack recorded for it.
JSValue Raise(JSContext* ctx, const Exception& error);

// Runs the body of a native function, translating any C++ exception into a
// pending JS exception so none unwinds through the engine.
template <typename Body>
JSValue Guard(JSContext* ctx, Body&& body) noexcept {
    try {
        return body();
    } catch (const Exception& error) {
        return Raise(ctx, error);
    } catch (const std::exception& error) {
        return Raise(ctx, Exception(error.what(), "", ErrorKind::internal));
    } catch (...) {
        return Raise(ctx, Exception("unknown error", "", ErrorKind::internal));
    }
}

}  // namespace js
}  // namespace rime
