#include "bindings/rime_module.h"

#include <rime/config.h>
#include <rime/key_table.h>
#include <rime/service.h>

#include <filesystem>

#include "bindings/component_data.h"
#include "bindings/input_spec.h"
#include "bindings/learnable_candidate.h"
#include "bindings/composition_view.h"
#include "bindings/dictionary.h"
#include "bindings/native_processor.h"
#include "bindings/native_translator.h"
#include "bindings/opencc.h"
#include "bindings/projection.h"
#include "bindings/user_dictionary.h"
#include "bindings/reverse.h"
#include "bindings/store.h"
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

bool ExportParseFunctions(JSContext* ctx, JSModuleDef* module) {
    JSValue parse_key =
        JS_NewCFunction2(ctx, ParseKey, "parseKey", 1, JS_CFUNC_generic, 0);
    JSValue parse_sequence = JS_NewCFunction2(
        ctx, ParseSequence, "parseSequence", 1, JS_CFUNC_generic, 0);
    return ExportValue(ctx, module, "parseKey", parse_key) &&
           ExportValue(ctx, module, "parseSequence", parse_sequence);
}

bool ExportKeyModifier(JSContext* ctx, JSModuleDef* module) {
    // rime's modifier bits, in the names rime's key syntax uses. Lock is Caps
    // Lock; a KeyInfo also reports the same bit as `caps`.
    static const struct {
        const char* name;
        int mask;
    } kFlags[] = {
        {"Shift", kShiftMask},     {"Lock", kLockMask},
        {"Control", kControlMask}, {"Alt", kAltMask},
        {"Super", kSuperMask},     {"Hyper", kHyperMask},
        {"Meta", kMetaMask},       {"Release", kReleaseMask},
    };
    JSValue table = JS_NewObject(ctx);
    if (JS_IsException(table)) {
        return false;
    }
    for (const auto& flag : kFlags) {
        JSValue value = JS_NewInt32(ctx, flag.mask);
        if (JS_IsException(value)) {
            JS_FreeValue(ctx, table);
            return false;
        }
        if (JS_SetPropertyStr(ctx, table, flag.name, value) < 0) {
            JS_FreeValue(ctx, value);
            JS_FreeValue(ctx, table);
            return false;
        }
    }
    if (JS_FreezeObject(ctx, table) < 0) {
        JS_FreeValue(ctx, table);
        return false;
    }
    return ExportValue(ctx, module, "KeyModifier", table);
}

// Reads installation.yaml afresh on every call. The deployer's user_id stays
// "unknown" until InstallationUpdate runs in this process, so a frontend that
// only initialises rime would otherwise export a stale value.
JSValue GetInstallationId(JSContext* ctx,
                          JSValueConst /*this_value*/,
                          int /*argc*/,
                          JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&]() -> JSValue {
        const Deployer& deployer = Service::instance().deployer();
        const std::filesystem::path file =
            deployer.user_data_dir / "installation.yaml";
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error)) {
            return JS_NULL;
        }
        std::string id;
        try {
            Config config;
            if (!config.LoadFromFile(file) ||
                !config.GetString("installation_id", &id) || id.empty()) {
                return JS_NULL;
            }
        } catch (...) {
            return JS_NULL;
        }
        return NewString(ctx, id).release();
    });
}

bool ExportSettings(JSContext* ctx, JSModuleDef* module) {
    const Deployer& deployer = Service::instance().deployer();
    JSValue distribution = JS_NewObject(ctx);
    if (JS_IsException(distribution)) {
        return false;
    }
    const bool built =
        JS_SetPropertyStr(
            ctx, distribution, "name",
            JS_NewString(ctx, deployer.distribution_name.c_str())) >= 0 &&
        JS_SetPropertyStr(
            ctx, distribution, "codeName",
            JS_NewString(ctx, deployer.distribution_code_name.c_str())) >= 0 &&
        JS_SetPropertyStr(
            ctx, distribution, "version",
            JS_NewString(ctx, deployer.distribution_version.c_str())) >= 0;
    if (!built) {
        JS_FreeValue(ctx, distribution);
        return false;
    }
    return ExportValue(ctx, module, "apiVersion", JS_NewInt32(ctx, 2)) &&
           ExportString(ctx, module, "version", RIME_VERSION) &&
           ExportString(ctx, module, "userDataDir",
                        deployer.user_data_dir.string()) &&
           ExportString(ctx, module, "sharedDataDir",
                        deployer.shared_data_dir.string()) &&
           ExportString(ctx, module, "userId", deployer.user_id) &&
           ExportString(ctx, module, "syncDir",
                        (deployer.sync_dir / deployer.user_id).string()) &&
           ExportValue(ctx, module, "distribution", distribution);
}

// One row per exported class: the name a script sees, the key it has in the
// module-private class table, and how it is registered. The same table drives
// registration, the table handed to InitRimeModule, and the export list, so the
// three cannot drift apart.
struct ClassExport {
    const char* name;
    const char* key;
    JSClassID Classes::* id;
    void (*register_class)(JSContext*, JSClassID*);
};

const ClassExport kClassExports[] = {
    {"Context", "context", &Classes::context, RegisterContext},
    {"Config", "config", &Classes::config, RegisterConfig},
    {"ConfigFile", "config_file", &Classes::config_file, RegisterConfigFile},
    {"Schema", "schema", &Classes::schema, RegisterSchema},
    {"Engine", "engine", &Classes::engine, RegisterEngine},
    {"Candidate", "candidate_view", &Classes::candidate_view,
     RegisterCandidateView},
    {"Segment", "segment_view", &Classes::segment_view, RegisterSegmentView},
    {"Composition", "composition_view", &Classes::composition_view,
     RegisterCompositionView},
    {"Subscription", "subscription", &Classes::subscription,
     RegisterSubscription},
    {"Reverse", "reverse", &Classes::reverse, RegisterReverse},
    {"Store", "store", &Classes::store, RegisterStore},
    {"ComponentData", "component_data", &Classes::component_data,
     RegisterComponentData},
    {"Dictionary", "dictionary", &Classes::dictionary, RegisterDictionary},
    {"UserDictionary", "user_dictionary", &Classes::user_dictionary,
     RegisterUserDictionary},
    {"Projection", "projection", &Classes::projection, RegisterProjection},
    {"Opencc", "opencc", &Classes::opencc, RegisterOpencc},
    {"Processor", "native_processor", &Classes::native_processor,
     RegisterNativeProcessor},
    {"Translator", "native_translator", &Classes::native_translator,
     RegisterNativeTranslator},
};

int InitRimeModule(JSContext* ctx, JSModuleDef* module) {
    JSValue table = JS_GetModulePrivateValue(ctx, module);
    if (!JS_IsObject(table)) {
        JS_FreeValue(ctx, table);
        JS_ThrowInternalError(ctx, "rime module lost its class table");
        return -1;
    }
    int status = 0;
    for (const auto& entry : kClassExports) {
        JSClassID class_id = 0;
        if (!ReadClassId(ctx, table, entry.key, &class_id) ||
            !ExportConstructor(ctx, module, entry.name, class_id)) {
            status = -1;
            break;
        }
    }
    JS_FreeValue(ctx, table);
    if (status == 0 && !ExportSettings(ctx, module)) {
        status = -1;
    }
    if (status == 0 && !ExportKeyModifier(ctx, module)) {
        status = -1;
    }
    if (status == 0 && !ExportParseFunctions(ctx, module)) {
        status = -1;
    }
    if (status == 0 && !ExportValue(ctx, module, "getInstallationId",
                                    JS_NewCFunction2(ctx, GetInstallationId,
                                                     "getInstallationId", 0,
                                                     JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 &&
        !ExportValue(ctx, module, "reverse",
                     JS_NewCFunction2(ctx, ReverseFactory, "reverse", 1,
                                      JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 &&
        !ExportValue(ctx, module, "reverseFile",
                     JS_NewCFunction2(ctx, ReverseFileFactory, "reverseFile", 1,
                                      JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 && !ExportValue(ctx, module, "store",
                                    JS_NewCFunction2(ctx, StoreFactory, "store",
                                                     1, JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 && !ExportValue(ctx, module, "componentData",
                                    JS_NewCFunction2(ctx, ComponentDataFactory,
                                                     "componentData", 2,
                                                     JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 &&
        !ExportValue(ctx, module, "dictionary",
                     JS_NewCFunction2(ctx, DictionaryFactory, "dictionary", 2,
                                      JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 && !ExportValue(ctx, module, "userDictionary",
                                    JS_NewCFunction2(ctx, UserDictionaryFactory,
                                                     "userDictionary", 2,
                                                     JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 &&
        !ExportValue(ctx, module, "projection",
                     JS_NewCFunction2(ctx, ProjectionFactory, "projection", 1,
                                      JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 &&
        !ExportValue(ctx, module, "opencc",
                     JS_NewCFunction2(ctx, OpenccFactory, "opencc", 1,
                                      JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 &&
        !ExportValue(ctx, module, "schema",
                     JS_NewCFunction2(ctx, SchemaFactory, "schema", 1,
                                      JS_CFUNC_generic, 0))) {
        status = -1;
    }
    if (status == 0 &&
        !ExportValue(ctx, module, "configFile",
                     JS_NewCFunction2(ctx, ConfigFileFactory, "configFile", 1,
                                      JS_CFUNC_generic, 0))) {
        status = -1;
    }
    return status;
}

}  // namespace

void RegisterRimeModule(JSContext* ctx, JSAtom iterator_atom, Classes* out) {
    Classes& classes = *out;
    for (const auto& entry : kClassExports) {
        entry.register_class(ctx, &(classes.*entry.id));
    }
    RegisterLearnableCandidate(ctx, &classes.learnable_candidate);
    RegisterNativeTranslatorIterator(ctx, iterator_atom, &classes);
    RegisterTranslationIterable(ctx, iterator_atom, classes);

    JSModuleDef* module = JS_NewCModule(ctx, "rime", InitRimeModule);
    if (!module) {
        ThrowPending(ctx);
    }

    Value table = NewObject(ctx);
    for (const auto& entry : kClassExports) {
        SetProperty(ctx, table.get(), entry.key,
                    NewNumber(ctx, classes.*entry.id).get());
    }
    JS_SetModulePrivateValue(ctx, module, table.release());

    for (const auto& entry : kClassExports) {
        if (JS_AddModuleExport(ctx, module, entry.name) < 0) {
            ThrowPending(ctx);
        }
    }
    for (const char* name : {"apiVersion",
                             "version",
                             "userDataDir",
                             "sharedDataDir",
                             "userId",
                             "syncDir",
                             "distribution",
                             "KeyModifier",
                             "parseKey",
                             "parseSequence",
                             "getInstallationId",
                             "reverse",
                             "reverseFile",
                             "store",
                             "componentData",
                             "dictionary",
                             "userDictionary",
                             "projection",
                             "opencc",
                             "schema",
                             "configFile"}) {
        if (JS_AddModuleExport(ctx, module, name) < 0) {
            ThrowPending(ctx);
        }
    }
}

}  // namespace js
}  // namespace rime
