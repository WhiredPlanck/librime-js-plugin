#include "bindings/rime_module.h"

#include <rime/schema.h>

#include "bindings/handle.h"
#include "lib/js/class.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

void RegisterSchema(JSContext* ctx, JSClassID* class_id) {
    // All of the schema's data is set as own properties when it is wrapped.
    DefineClass(ctx, "Schema", class_id, nullptr, 0, DestroyHandle<Schema*>);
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
    SetProperty(ctx, object.get(), "selectKeys",
                NewString(ctx, schema->select_keys()).get());
    Value config_value(ctx, MakeConfig(ctx, classes, schema->config(), lease));
    SetProperty(ctx, object.get(), "config", config_value.get());
    return object.release();
}

}  // namespace js
}  // namespace rime
