#include "bindings/rime_module.h"

#include <rime/service.h>

#include "bindings/input_spec.h"
#include "gear/js_translation_source.h"
#include "lib/js/runtime.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

const Classes& Bindings(JSContext* ctx) {
    return *Runtime::From(ctx)->bindings();
}

const Classes& Bindings(JSRuntime* runtime) {
    return *Runtime::From(runtime)->bindings();
}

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
    if (JS_IsException(prototype)) {
        JS_FreeValue(ctx, function);
        return false;
    }
    JS_SetConstructor(ctx, function, prototype);
    JS_FreeValue(ctx, prototype);
    // Takes ownership of the function.
    if (JS_SetModuleExport(ctx, module, name, function) < 0) {
        return false;
    }
    return true;
}

bool ExportValue(JSContext* ctx,
                 JSModuleDef* module,
                 const char* name,
                 JSValue value) {
    if (JS_IsException(value)) {
        return false;
    }
    // Takes ownership of the value.
    return JS_SetModuleExport(ctx, module, name, value) >= 0;
}

// Module initialisation runs inside quickjs's own frames, so nothing here may
// throw: a C++ exception crossing them is undefined behaviour.
bool ExportString(JSContext* ctx,
                  JSModuleDef* module,
                  const char* name,
                  const std::string& text) {
    return ExportValue(ctx, module, name,
                       JS_NewStringLen(ctx, text.data(), text.size()));
}

bool ExportParseKey(JSContext* ctx, JSModuleDef* module) {
    JSValue function =
        JS_NewCFunction2(ctx, ParseKey, "parseKey", 1, JS_CFUNC_generic, 0);
    return ExportValue(ctx, module, "parseKey", function);
}

bool ExportSettings(JSContext* ctx, JSModuleDef* module) {
    const Deployer& deployer = Service::instance().deployer();
    return ExportValue(ctx, module, "apiVersion", JS_NewInt32(ctx, 2)) &&
           ExportString(ctx, module, "version", RIME_VERSION) &&
           ExportString(ctx, module, "userDataDir",
                        deployer.user_data_dir.string()) &&
           ExportString(ctx, module, "sharedDataDir",
                        deployer.shared_data_dir.string());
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
        {"Candidate", "candidate_view"},
        {"Segment", "segment_view"},
        {"Subscription", "subscription"},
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
    if (status == 0 && !ExportSettings(ctx, module)) {
        status = -1;
    }
    if (status == 0 && !ExportParseKey(ctx, module)) {
        status = -1;
    }
    return status;
}

}  // namespace

void RegisterRimeModule(JSContext* ctx, JSAtom iterator_atom, Classes* out) {
    Classes& classes = *out;
    RegisterCandidateView(ctx, &classes.candidate_view);
    RegisterSegmentView(ctx, &classes.segment_view);
    RegisterSubscription(ctx, &classes.subscription);
    RegisterContext(ctx, &classes.context);
    RegisterConfig(ctx, &classes.config);
    RegisterSchema(ctx, &classes.schema);
    RegisterEngine(ctx, &classes.engine);
    RegisterTranslationIterable(ctx, iterator_atom, classes);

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
    SetProperty(ctx, table.get(), "candidate_view",
                NewNumber(ctx, classes.candidate_view).get());
    SetProperty(ctx, table.get(), "segment_view",
                NewNumber(ctx, classes.segment_view).get());
    SetProperty(ctx, table.get(), "subscription",
                NewNumber(ctx, classes.subscription).get());
    JS_SetModulePrivateValue(ctx, module, table.release());

    for (const char* name :
         {"Context", "Config", "Schema", "Engine", "Candidate", "Segment",
          "Subscription", "apiVersion", "version", "userDataDir",
          "sharedDataDir", "parseKey"}) {
        if (JS_AddModuleExport(ctx, module, name) < 0) {
            ThrowPending(ctx);
        }
    }
}

}  // namespace js
}  // namespace rime
