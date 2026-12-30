#include "bindings/opencc.h"

#include <string>
#include <vector>

#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "compat/opencc.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

using ConverterHandle = an<compat::OpenccConverter>;

ConverterHandle Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<ConverterHandle>(ctx, this_value, Bindings(ctx).opencc,
                                         "opencc");
}

JSValue ConvertText(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "convertText requires text");
        }
        const std::string text = ToString(ctx, argv[0]);
        std::string converted;
        if (!Self(ctx, self)->ConvertText(text, &converted)) {
            return NewString(ctx, text).release();
        }
        return NewString(ctx, converted).release();
    });
}

JSValue ConvertWord(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "convertWord requires text");
        }
        std::vector<std::string> forms;
        if (!Self(ctx, self)->ConvertWord(ToString(ctx, argv[0]), &forms)) {
            return JS_NULL;
        }
        Value result = NewArray(ctx);
        uint32_t index = 0;
        for (const std::string& form : forms) {
            SetElement(ctx, result.get(), index++, NewString(ctx, form).get());
        }
        return result.release();
    });
}

JSValue RandomConvertText(JSContext* ctx,
                          JSValueConst self,
                          int argc,
                          JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "randomConvertText requires text");
        }
        const std::string text = ToString(ctx, argv[0]);
        std::string converted;
        if (!Self(ctx, self)->RandomConvertText(text, &converted)) {
            return NewString(ctx, text).release();
        }
        return NewString(ctx, converted).release();
    });
}

}  // namespace

void RegisterOpencc(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"convertText", ConvertText, 1},
        {"convertWord", ConvertWord, 1},
        {"randomConvertText", RandomConvertText, 1},
    };
    DefineClass(ctx, "Opencc", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]),
                DestroyHandle<ConverterHandle>);
}

JSValue OpenccFactory(JSContext* ctx,
                      JSValueConst /*this_value*/,
                      int argc,
                      JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "opencc requires a config file name");
        }
        const std::string config = ToString(ctx, argv[0]);
        if (config.empty()) {
            return JS_ThrowTypeError(ctx, "opencc requires a config file name");
        }
        try {
            return WrapHandle(
                       ctx, Bindings(ctx).opencc, compat::OpenOpencc(config),
                       Runtime::From(ctx)->calls().FrameLease(), "opencc")
                .release();
        } catch (const std::exception& error) {
            throw Exception(error.what(), "");
        }
    });
}

}  // namespace js
}  // namespace rime
