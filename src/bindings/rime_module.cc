#include "bindings/rime_module.h"

#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

// The host owns every wrapped object, so none of these classes can be built
// from a script; the exported constructors exist for `instanceof` only.
JSValue RejectConstruction(JSContext* ctx,
                           JSValueConst /*this_value*/,
                           int /*argc*/,
                           JSValueConst* /*argv*/) noexcept {
    return JS_ThrowTypeError(
        ctx, "this type is provided by the host and cannot be constructed");
}

// Reads a class id without letting a C++ exception escape into the engine's
// module initialisation callback.
bool ReadClassId(JSContext* ctx,
                 JSValueConst table,
                 const char* name,
                 JSClassID* class_id) {
    JSValue value = JS_GetPropertyStr(ctx, table, name);
    if (JS_IsException(value)) {
        return false;
    }
    int32_t number = 0;
    const bool ok = JS_ToInt32(ctx, &number, value) == 0;
    JS_FreeValue(ctx, value);
    if (!ok) {
        return false;
    }
    *class_id = static_cast<JSClassID>(number);
    return true;
}

bool ExportConstructor(JSContext* ctx,
                       JSModuleDef* module,
                       const char* name,
                       JSClassID class_id) {
    JSValue function = JS_NewCFunction2(ctx, RejectConstruction, name, 0,
                                        JS_CFUNC_constructor, 0);
    if (JS_IsException(function)) {
        return false;
    }
    JSValue prototype = JS_GetClassProto(ctx, class_id);
    JS_SetConstructor(ctx, function, prototype);
    JS_FreeValue(ctx, prototype);
    // Takes ownership of the function.
    if (JS_SetModuleExport(ctx, module, name, function) < 0) {
        return false;
    }
    return true;
}

int InitRimeModule(JSContext* ctx, JSModuleDef* module) {
    JSValue table = JS_GetModulePrivateValue(ctx, module);
    if (!JS_IsObject(table)) {
        JS_FreeValue(ctx, table);
        JS_ThrowInternalError(ctx, "rime module lost its class table");
        return -1;
    }
    static const struct {
        const char* export_name;
        const char* key;
    } kClassExports[] = {
        {"Context", "context"},
        {"Config", "config"},
        {"Schema", "schema"},
        {"Engine", "engine"},
    };
    int status = 0;
    for (const auto& entry : kClassExports) {
        JSClassID class_id = 0;
        if (!ReadClassId(ctx, table, entry.key, &class_id) ||
            !ExportConstructor(ctx, module, entry.export_name, class_id)) {
            status = -1;
            break;
        }
    }
    JS_FreeValue(ctx, table);
    return status;
}

}  // namespace

Classes RegisterRimeModule(JSContext* ctx) {
    Classes classes;
    RegisterContext(ctx, &classes.context);
    RegisterConfig(ctx, &classes.config);
    RegisterSchema(ctx, &classes.schema);
    RegisterEngine(ctx, &classes.engine);

    JSModuleDef* module = JS_NewCModule(ctx, "rime", InitRimeModule);
    if (!module) {
        ThrowPending(ctx);
    }

    Value table = NewObject(ctx);
    SetProperty(ctx, table.get(), "context",
                NewNumber(ctx, classes.context).get());
    SetProperty(ctx, table.get(), "config",
                NewNumber(ctx, classes.config).get());
    SetProperty(ctx, table.get(), "schema",
                NewNumber(ctx, classes.schema).get());
    SetProperty(ctx, table.get(), "engine",
                NewNumber(ctx, classes.engine).get());
    JS_SetModulePrivateValue(ctx, module, table.release());

    for (const char* name : {"Context", "Config", "Schema", "Engine"}) {
        if (JS_AddModuleExport(ctx, module, name) < 0) {
            ThrowPending(ctx);
        }
    }
    return classes;
}

}  // namespace js
}  // namespace rime
