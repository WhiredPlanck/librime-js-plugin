#include "bindings/rime_module.h"

#include <rime/config.h>
#include <rime/schema.h>

#include <memory>
#include <string>
#include <utility>

#include "bindings/handle.h"
#include "compat/config.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

struct SchemaState {
    Schema* native = nullptr;
    std::string schema_id;
    std::string schema_name;
    std::string select_keys;
    int page_size = 5;
    bool page_down_cycle = false;
    an<Config> snapshot_config;
};

using SchemaHandle = std::shared_ptr<SchemaState>;

SchemaHandle State(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<SchemaHandle>(ctx, this_value, Bindings(ctx).schema,
                                      "schema");
}

SchemaHandle LiveState(Schema* schema) {
    auto state = std::make_shared<SchemaState>();
    state->native = schema;
    state->schema_id = schema->schema_id();
    state->schema_name = schema->schema_name();
    state->select_keys = schema->select_keys();
    state->page_size = schema->page_size();
    state->page_down_cycle = schema->page_down_cycle();
    return state;
}

SchemaHandle SnapshotState(compat::SchemaSnapshot snapshot) {
    auto state = std::make_shared<SchemaState>();
    state->schema_id = std::move(snapshot.schema_id);
    state->schema_name = std::move(snapshot.schema_name);
    state->select_keys = std::move(snapshot.select_keys);
    state->page_size = snapshot.page_size;
    state->page_down_cycle = snapshot.page_down_cycle;
    state->snapshot_config = std::move(snapshot.config);
    return state;
}

JSValue ReadSelectKeys(JSContext* ctx,
                       JSValueConst self,
                       int /*argc*/,
                       JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        const SchemaHandle state = State(ctx, self);
        return NewString(ctx, state->native ? state->native->select_keys()
                                            : state->select_keys)
            .release();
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
        const SchemaHandle state = State(ctx, self);
        const std::string keys = ToString(ctx, argv[0]);
        if (state->native) {
            state->native->set_select_keys(keys);
        } else {
            state->select_keys = keys;
        }
        return JS_UNDEFINED;
    });
}

Value MakeSchemaObject(JSContext* ctx,
                       const Classes& classes,
                       const SchemaHandle& state,
                       LeaseRef lease) {
    Value object = WrapHandle(ctx, classes.schema, state, lease, "schema");
    SetProperty(ctx, object.get(), "schemaId",
                NewString(ctx, state->schema_id).get());
    SetProperty(ctx, object.get(), "schemaName",
                NewString(ctx, state->schema_name).get());
    SetProperty(ctx, object.get(), "pageSize",
                NewNumber(ctx, static_cast<double>(state->page_size)).get());
    SetProperty(ctx, object.get(), "pageDownCycle",
                NewBool(ctx, state->page_down_cycle).get());
    Value config_value(
        ctx,
        state->native
            ? MakeConfig(ctx, classes, state->native->config(), lease)
            : MakeOwnedConfig(ctx, classes, state->snapshot_config, lease));
    SetProperty(ctx, object.get(), "config", config_value.get());
    return object;
}

}  // namespace

void RegisterSchema(JSContext* ctx, JSClassID* class_id) {
    // The data is a snapshot except selectKeys, which the native selector
    // reads while it runs.
    DefineClass(ctx, "Schema", class_id, nullptr, 0,
                DestroyHandle<SchemaHandle>);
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
    return MakeSchemaObject(ctx, classes, LiveState(schema), std::move(lease))
        .release();
}

JSValue SchemaFactory(JSContext* ctx,
                      JSValueConst /*this_value*/,
                      int argc,
                      JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "schema requires a schema id");
        }
        const std::string schema_id = ToString(ctx, argv[0]);
        if (schema_id.empty()) {
            return JS_ThrowTypeError(ctx, "schema requires a schema id");
        }
        try {
            auto snapshot = compat::OpenSchemaSnapshot(schema_id);
            if (!snapshot) {
                return JS_NULL;
            }
            return MakeSchemaObject(ctx, Bindings(ctx),
                                    SnapshotState(std::move(*snapshot)),
                                    Runtime::From(ctx)->calls().FrameLease())
                .release();
        } catch (const std::exception& error) {
            throw Exception(error.what(), "");
        }
    });
}

}  // namespace js
}  // namespace rime
