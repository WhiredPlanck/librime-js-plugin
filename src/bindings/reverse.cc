#include "bindings/reverse.h"

#include <rime/dict/reverse_lookup_dictionary.h>

#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "compat/rime.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"

namespace rime {
namespace js {
namespace {

using Lookup = an<ReverseDb>;

Lookup Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<Lookup>(ctx, this_value, Bindings(ctx).reverse,
                                "reverse");
}

JSValue LookupText(JSContext* ctx,
                   JSValueConst self,
                   int argc,
                   JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "lookup requires text");
        }
        string result;
        if (!Self(ctx, self)->Lookup(ToString(ctx, argv[0]), &result)) {
            return JS_NULL;
        }
        return NewString(ctx, result).release();
    });
}

JSValue LookupStems(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "lookupStems requires text");
        }
        string result;
        if (!Self(ctx, self)->Lookup(ToString(ctx, argv[0]) + "\x1fstem",
                                     &result)) {
            return JS_NULL;
        }
        return NewString(ctx, result).release();
    });
}

}  // namespace

void RegisterReverse(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"lookup", LookupText, 1},
        {"lookupStems", LookupStems, 1},
    };
    DefineClass(ctx, "Reverse", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyHandle<Lookup>);
}

JSValue MakeReverse(JSContext* ctx,
                    const Classes& classes,
                    const std::string& name) {
    try {
        return WrapHandle(ctx, classes.reverse, compat::OpenReverse(name),
                          Runtime::From(ctx)->calls().FrameLease(), "reverse")
            .release();
    } catch (const std::exception& error) {
        throw Exception(error.what(), "");
    }
}

JSValue ReverseFactory(JSContext* ctx,
                       JSValueConst /*this_value*/,
                       int argc,
                       JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "reverse requires a dictionary name");
        }
        return MakeReverse(ctx, Bindings(ctx), ToString(ctx, argv[0]));
    });
}

}  // namespace js
}  // namespace rime