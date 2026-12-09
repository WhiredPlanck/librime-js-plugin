#include "bindings/projection.h"

#include <rime/algo/algebra.h>
#include <rime/config.h>

#include <string>

#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "compat/rime.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"

namespace rime {
namespace js {
namespace {

using ProjectionHandle = an<Projection>;

ProjectionHandle Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<ProjectionHandle>(
        ctx, this_value, Bindings(ctx).projection, "projection");
}

JSValue Apply(JSContext* ctx,
              JSValueConst self,
              int argc,
              JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "apply requires text");
        }
        std::string text = ToString(ctx, argv[0]);
        if (!Self(ctx, self)->Apply(&text)) {
            return JS_NULL;
        }
        return NewString(ctx, text).release();
    });
}

}  // namespace

void RegisterProjection(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"apply", Apply, 1},
    };
    DefineClass(ctx, "Projection", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]),
                DestroyHandle<ProjectionHandle>);
}

JSValue ProjectionFactory(JSContext* ctx,
                          JSValueConst /*this_value*/,
                          int argc,
                          JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1 || !JS_IsArray(argv[0])) {
            return JS_ThrowTypeError(ctx,
                                     "projection requires an array of rules");
        }
        auto rules = New<ConfigList>();
        const int32_t count =
            ToInt32(ctx, GetProperty(ctx, argv[0], "length").get());
        for (int32_t index = 0; index < count; ++index) {
            Value rule = GetElement(ctx, argv[0], index);
            if (!JS_IsString(rule.get())) {
                return JS_ThrowTypeError(ctx,
                                         "projection rules must be strings");
            }
            rules->Append(New<ConfigValue>(ToString(ctx, rule.get())));
        }
        try {
            auto projection = compat::MakeProjection(std::move(rules));
            return WrapHandle(ctx, Bindings(ctx).projection,
                              ProjectionHandle(projection.release()),
                              LeaseRef(), "projection")
                .release();
        } catch (const std::exception& error) {
            throw Exception(error.what(), "");
        }
    });
}

}  // namespace js
}  // namespace rime
