// Smoke tests for the quickjs-ng runtime as this plugin uses it: a single
// context, a custom module loader, exceptions that carry a stack, and the
// interrupt handler that backs the script execution timeout.
//
// They only touch the C API, so they stay valid while the binding layer is
// rewritten.

#include <gtest/gtest.h>

#include <cstring>
#include <stdexcept>
#include <string>

#include "lib/js/value.h"
#include "quickjs-libc.h"
#include "quickjs.h"

namespace {

constexpr const char* kModuleName = "test:greeting";

constexpr const char* kModuleSource =
    "export function greet(name) { return 'hello, ' + name; }\n"
    "export const answer = 42;\n";

// Loads the module above from memory and hands everything else to the libc
// loader, which serves the "std" and "os" modules.
JSModuleDef* LoadModule(JSContext* ctx,
                        const char* module_name,
                        void* opaque,
                        JSValueConst attributes) {
    if (std::strcmp(module_name, kModuleName) != 0) {
        return js_module_loader(ctx, module_name, opaque, attributes);
    }
    JSValue module =
        JS_Eval(ctx, kModuleSource, std::strlen(kModuleSource), kModuleName,
                JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(module)) {
        return nullptr;
    }
    // The module is already registered with the runtime, so the wrapper value
    // can be released right away. libc's own loader does the same.
    auto* def = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(module));
    JS_FreeValue(ctx, module);
    return def;
}

class Runtime {
public:
    Runtime() {
        rt_ = JS_NewRuntime();
        if (!rt_) {
            return;
        }
        // The std/os modules keep per-runtime state, so the handlers must be
        // set up before any of them is imported.
        js_std_init_handlers(rt_);
        JS_SetModuleLoaderFunc2(rt_, nullptr, LoadModule, nullptr, nullptr);
        ctx_ = JS_NewContext(rt_);
        if (!ctx_) {
            js_std_free_handlers(rt_);
            JS_FreeRuntime(rt_);
            rt_ = nullptr;
            return;
        }
        // Same set of libc modules the plugin registers.
        js_init_module_std(ctx_, "std");
        js_init_module_os(ctx_, "os");
    }

    ~Runtime() {
        if (ctx_) {
            JS_FreeContext(ctx_);
        }
        if (rt_) {
            js_std_free_handlers(rt_);
            JS_FreeRuntime(rt_);
        }
    }

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    bool ok() const { return rt_ && ctx_; }
    JSRuntime* rt() const { return rt_; }
    JSContext* ctx() const { return ctx_; }

    // The stack top is recorded at runtime creation and is thread bound, so it
    // has to be refreshed on every entry from the host into JS.
    JSValue Eval(const std::string& source, int flags = JS_EVAL_TYPE_GLOBAL) {
        JS_UpdateStackTop(rt_);
        JSValue value =
            JS_Eval(ctx_, source.c_str(), source.size(), "<test>", flags);
        // A module that throws while being evaluated rejects the promise it
        // returns instead of raising; fold both into one error path.
        if (JS_PromiseState(ctx_, value) == JS_PROMISE_REJECTED) {
            JSValue reason = JS_PromiseResult(ctx_, value);
            JS_FreeValue(ctx_, value);
            return JS_Throw(ctx_, reason);
        }
        return value;
    }

    std::string String(JSValueConst value) {
        const char* text = JS_ToCString(ctx_, value);
        if (!text) {
            ADD_FAILURE() << "JS_ToCString failed";
            return std::string();
        }
        std::string result(text);
        JS_FreeCString(ctx_, text);
        return result;
    }

    // Message plus stack of the pending exception, then clears it. The stack
    // property holds the call frames only, so the message has to come from the
    // error itself.
    std::string DescribeException() {
        JSValue error = JS_GetException(ctx_);
        std::string description = String(error);
        JSValue stack = JS_GetPropertyStr(ctx_, error, "stack");
        if (!JS_IsUndefined(stack)) {
            const std::string frames = String(stack);
            if (!frames.empty()) {
                description += "\n" + frames;
            }
        }
        JS_FreeValue(ctx_, stack);
        JS_FreeValue(ctx_, error);
        return description;
    }

    std::string Property(JSValueConst object, const char* name) {
        JSValue value = JS_GetPropertyStr(ctx_, object, name);
        std::string text = String(value);
        JS_FreeValue(ctx_, value);
        return text;
    }

private:
    JSRuntime* rt_ = nullptr;
    JSContext* ctx_ = nullptr;
};

TEST(QuickJsRuntime, ImportsModuleThroughLoader) {
    Runtime rt;
    ASSERT_TRUE(rt.ok());

    JSValue value = rt.Eval(
        "import { greet, answer } from 'test:greeting';\n"
        "globalThis.result = greet('rime') + ':' + answer;",
        JS_EVAL_TYPE_MODULE);
    ASSERT_FALSE(JS_IsException(value)) << rt.DescribeException();
    JS_FreeValue(rt.ctx(), value);

    JSValue global = JS_GetGlobalObject(rt.ctx());
    JSValue result = JS_GetPropertyStr(rt.ctx(), global, "result");
    EXPECT_EQ(rt.String(result), "hello, rime:42");
    JS_FreeValue(rt.ctx(), result);
    JS_FreeValue(rt.ctx(), global);
}

TEST(QuickJsRuntime, ExposesLibcModules) {
    Runtime rt;
    ASSERT_TRUE(rt.ok());

    JSValue value = rt.Eval(
        "import * as std from 'std';\n"
        "globalThis.hasStd = typeof std.open === 'function';",
        JS_EVAL_TYPE_MODULE);
    ASSERT_FALSE(JS_IsException(value)) << rt.DescribeException();
    JS_FreeValue(rt.ctx(), value);

    JSValue global = JS_GetGlobalObject(rt.ctx());
    JSValue has_std = JS_GetPropertyStr(rt.ctx(), global, "hasStd");
    EXPECT_TRUE(JS_ToBool(rt.ctx(), has_std));
    JS_FreeValue(rt.ctx(), has_std);
    JS_FreeValue(rt.ctx(), global);
}

TEST(QuickJsRuntime, ReportsModuleRejectionAsException) {
    Runtime rt;
    ASSERT_TRUE(rt.ok());

    JSValue value =
        rt.Eval("throw new Error('module boom');", JS_EVAL_TYPE_MODULE);
    ASSERT_TRUE(JS_IsException(value));
    JS_FreeValue(rt.ctx(), value);

    const std::string description = rt.DescribeException();
    EXPECT_NE(description.find("module boom"), std::string::npos)
        << description;
}

TEST(QuickJsRuntime, ReportsExceptionWithStack) {
    Runtime rt;
    ASSERT_TRUE(rt.ok());

    JSValue value = rt.Eval(
        "function boom() { throw new Error('sync boom'); }\n"
        "boom();");
    ASSERT_TRUE(JS_IsException(value));
    JS_FreeValue(rt.ctx(), value);

    const std::string description = rt.DescribeException();
    EXPECT_NE(description.find("sync boom"), std::string::npos) << description;
    // The stack must name the evaluating file so a script error can be traced
    // back to its origin.
    EXPECT_NE(description.find("<test>:"), std::string::npos) << description;
}

TEST(QuickJsRuntime, ReportsNonErrorThrow) {
    Runtime rt;
    ASSERT_TRUE(rt.ok());

    JSValue value = rt.Eval("throw 'plain string';");
    ASSERT_TRUE(JS_IsException(value));
    JS_FreeValue(rt.ctx(), value);

    // Scripts are free to throw a non-Error value; it still has to be shown.
    EXPECT_EQ(rt.DescribeException(), "plain string");
}

TEST(QuickJsRuntime, InterruptHandlerStopsRunawayScript) {
    Runtime rt;
    ASSERT_TRUE(rt.ok());

    struct Budget {
        int ticks;
        int limit;
    } budget{0, 1000};

    JS_SetInterruptHandler(
        rt.rt(),
        [](JSContext* /*ctx*/, void* opaque) -> int {
            auto* budget = static_cast<Budget*>(opaque);
            return ++budget->ticks > budget->limit ? 1 : 0;
        },
        &budget);

    JSValue value = rt.Eval("while (true) {}");
    EXPECT_TRUE(JS_IsException(value));
    JS_FreeValue(rt.ctx(), value);
    JS_SetInterruptHandler(rt.rt(), nullptr, nullptr);
    // The handler ran, so the loop was actually interrupted instead of hanging.
    EXPECT_GT(budget.ticks, 0);
}

TEST(QuickJsRuntime, ScriptErrorKeepsClassAndStackAcrossCpp) {
    Runtime rt;
    ASSERT_TRUE(rt.ok());
    JSContext* ctx = rt.ctx();
    const struct {
        const char* name;
        rime::js::ErrorKind kind;
    } cases[] = {
        {"TypeError", rime::js::ErrorKind::type},
        {"RangeError", rime::js::ErrorKind::range},
        {"InternalError", rime::js::ErrorKind::internal},
    };
    for (const auto& item : cases) {
        const std::string source = std::string("function boom() { throw new ") +
                                   item.name + "('from script'); }\nboom();";
        JSValue value = rt.Eval(source);
        ASSERT_TRUE(JS_IsException(value));
        JS_FreeValue(ctx, value);

        try {
            rime::js::ThrowPending(ctx);
            FAIL() << "the script error must cross into C++";
        } catch (const rime::js::Exception& error) {
            EXPECT_EQ(error.kind(), item.kind);
            EXPECT_EQ(std::string(error.what()), "from script");
            EXPECT_NE(error.stack().find("<test>:"), std::string::npos);
            JSValue again = rime::js::Raise(ctx, error);
            ASSERT_TRUE(JS_IsException(again));
        }

        JSValue error = JS_GetException(ctx);
        EXPECT_EQ(rt.Property(error, "name"), item.name);
        EXPECT_EQ(rt.Property(error, "message"), "from script");
        EXPECT_NE(rt.Property(error, "stack").find("<test>:"),
                  std::string::npos);
        JS_FreeValue(ctx, error);
    }
}

TEST(QuickJsRuntime, HostileErrorAccessorsDoNotLoseTheOriginalError) {
    Runtime rt;
    ASSERT_TRUE(rt.ok());
    JSContext* ctx = rt.ctx();

    JSValue value = rt.Eval(
        "const error = new TypeError('original');\n"
        "Object.defineProperty(error, 'name', {\n"
        "  get() { throw new Error('hostile'); }\n"
        "});\n"
        "throw error;");
    ASSERT_TRUE(JS_IsException(value));
    JS_FreeValue(ctx, value);

    try {
        rime::js::ThrowPending(ctx);
        FAIL() << "the script error must cross into C++";
    } catch (const rime::js::Exception& error) {
        EXPECT_EQ(error.kind(), rime::js::ErrorKind::error);
        EXPECT_EQ(std::string(error.what()), "original");
    }
}

TEST(QuickJsRuntime, GuardMapsCppErrorsToJavaScriptClasses) {
    Runtime rt;
    ASSERT_TRUE(rt.ok());
    JSContext* ctx = rt.ctx();

    JSValue value = rime::js::Guard(ctx, []() -> JSValue {
        throw rime::js::Exception("no longer live", "at callback");
    });
    ASSERT_TRUE(JS_IsException(value));
    JSValue error = JS_GetException(ctx);
    EXPECT_EQ(rt.Property(error, "name"), "Error");
    EXPECT_EQ(rt.Property(error, "message"), "no longer live");
    EXPECT_EQ(rt.Property(error, "stack"), "at callback");
    JS_FreeValue(ctx, error);

    value = rime::js::Guard(ctx, []() -> JSValue {
        throw rime::js::Exception("bad argument", "",
                                  rime::js::ErrorKind::type);
    });
    ASSERT_TRUE(JS_IsException(value));
    error = JS_GetException(ctx);
    EXPECT_EQ(rt.Property(error, "name"), "TypeError");
    EXPECT_EQ(rt.Property(error, "message"), "bad argument");
    JS_FreeValue(ctx, error);

    value = rime::js::Guard(
        ctx, []() -> JSValue { throw std::runtime_error("bad state"); });
    ASSERT_TRUE(JS_IsException(value));
    error = JS_GetException(ctx);
    EXPECT_EQ(rt.Property(error, "name"), "InternalError");
    EXPECT_EQ(rt.Property(error, "message"), "bad state");
    JS_FreeValue(ctx, error);
}

}  // namespace
