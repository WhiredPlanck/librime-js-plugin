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

// Opens a reverse handle and turns a failed open into a script error. The
// opener runs inside the try because loading the file is what throws.
template <typename Open>
JSValue WrapReverse(JSContext* ctx, const Classes& classes, Open open) {
    try {
        return WrapHandle(ctx, classes.reverse, open(),
                          Runtime::From(ctx)->calls().FrameLease(), "reverse")
            .release();
    } catch (const std::exception& error) {
        throw Exception(error.what(), "");
    }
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
    return WrapReverse(ctx, classes,
                       [&] { return compat::OpenReverse(name); });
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

JSValue MakeReverseFile(JSContext* ctx,
                        const Classes& classes,
                        const std::string& file) {
    return WrapReverse(ctx, classes,
                       [&] { return compat::OpenReverseFile(file); });
}

JSValue ReverseFileFactory(JSContext* ctx,
                           JSValueConst /*this_value*/,
                           int argc,
                           JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx,
                                     "reverseFile requires a file name");
        }
        return MakeReverseFile(ctx, Bindings(ctx), ToString(ctx, argv[0]));
    });
}

}  // namespace js
}  // namespace rime