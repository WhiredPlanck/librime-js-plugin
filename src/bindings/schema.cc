#include "bindings/rime_module.h"

#include <rime/schema.h>

#include "bindings/handle.h"
#include "lib/js/class.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

Schema* Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<Schema*>(ctx, this_value, Bindings(ctx).schema,
                                 "schema");
}

JSValue ReadSelectKeys(JSContext* ctx,
                       JSValueConst self,
                       int /*argc*/,
                       JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        return NewString(ctx, Self(ctx, self)->select_keys()).release();
    });
}

JSValue WriteSelectKeys(JSContext* ctx,
                        JSValueConst self,
                        int argc,
                        JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "selectKeys requires a string");
        }
        Self(ctx, self)->set_select_keys(ToString(ctx, argv[0]));
        return JS_UNDEFINED;
    });
}

}  // namespace

void RegisterSchema(JSContext* ctx, JSClassID* class_id) {
    // The data is a snapshot except selectKeys, which the native selector
    // reads while it runs.
    DefineClass(ctx, "Schema", class_id, nullptr, 0, DestroyHandle<Schema*>);
    static const Accessor kAccessors[] = {
        {"selectKeys", ReadSelectKeys, WriteSelectKeys},
    };
    DefineAccessors(ctx, *class_id, kAccessors,
                    sizeof(kAccessors) / sizeof(kAccessors[0]));
}

JSValue MakeSchema(JSContext* ctx,
                   const Classes& classes,
                   Schema* schema,
                   LeaseRef lease) {
    if (!schema) {
        return JS_NULL;
    }
    Value object = WrapHandle(ctx, classes.schema, schema, lease, "schema");
    SetProperty(ctx, object.get(), "schemaId",
                NewString(ctx, schema->schema_id()).get());
    SetProperty(ctx, object.get(), "schemaName",
                NewString(ctx, schema->schema_name()).get());
    SetProperty(ctx, object.get(), "pageSize",
                NewNumber(ctx, static_cast<double>(schema->page_size())).get());
    SetProperty(ctx, object.get(), "pageDownCycle",
                NewBool(ctx, schema->page_down_cycle()).get());
    Value config_value(ctx, MakeConfig(ctx, classes, schema->config(), lease));
    SetProperty(ctx, object.get(), "config", config_value.get());
    return object.release();
}

}  // namespace js
}  // namespace rime
