#include "bindings/rime_module.h"

#include <rime/config.h>

#include "lib/js/class.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

// Set once per registration; see the note on Classes.
JSClassID g_class_id = 0;

Config* Self(JSContext* ctx, JSValueConst this_value) {
    return static_cast<Config*>(ThisPointer(ctx, this_value, g_class_id));
}

std::string PathArg(JSContext* ctx, JSValueConst value) {
    return ToString(ctx, value);
}

// Config::SetBool, SetDouble and SetString(string) each forward to SetItem,
// but are not exported from a shared librime, so a plugin that resolves rime
// through rime.dll on Windows writes the item itself. Doing it for every type
// keeps the four setters the same shape.
bool SetValue(Config* config, const std::string& path, an<ConfigItem> value) {
    return config->SetItem(path, std::move(value));
}

// Absent keys read as undefined rather than false or an empty string, so a
// script can tell "not set" from "set to the default".
JSValue GetBool(JSContext* ctx,
                JSValueConst self,
                int argc,
                JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "getBool requires a path");
        }
        bool value = false;
        if (!Self(ctx, self)->GetBool(PathArg(ctx, argv[0]), &value)) {
            return JS_UNDEFINED;
        }
        return JS_NewBool(ctx, value);
    });
}

JSValue GetInt(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "getInt requires a path");
        }
        int value = 0;
        if (!Self(ctx, self)->GetInt(PathArg(ctx, argv[0]), &value)) {
            return JS_UNDEFINED;
        }
        return JS_NewInt32(ctx, value);
    });
}

JSValue GetDouble(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "getDouble requires a path");
        }
        double value = 0;
        if (!Self(ctx, self)->GetDouble(PathArg(ctx, argv[0]), &value)) {
            return JS_UNDEFINED;
        }
        return JS_NewFloat64(ctx, value);
    });
}

JSValue GetString(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "getString requires a path");
        }
        string value;
        if (!Self(ctx, self)->GetString(PathArg(ctx, argv[0]), &value)) {
            return JS_UNDEFINED;
        }
        return NewString(ctx, value).release();
    });
}

JSValue GetListSize(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "getListSize requires a path");
        }
        return JS_NewInt64(
            ctx, static_cast<int64_t>(
                     Self(ctx, self)->GetListSize(PathArg(ctx, argv[0]))));
    });
}

JSValue IsNull(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "isNull requires a path");
        }
        return JS_NewBool(ctx, Self(ctx, self)->IsNull(PathArg(ctx, argv[0])));
    });
}

JSValue IsValue(JSContext* ctx,
                JSValueConst self,
                int argc,
                JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "isValue requires a path");
        }
        return JS_NewBool(ctx, Self(ctx, self)->IsValue(PathArg(ctx, argv[0])));
    });
}

JSValue IsList(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "isList requires a path");
        }
        return JS_NewBool(ctx, Self(ctx, self)->IsList(PathArg(ctx, argv[0])));
    });
}

JSValue IsMap(JSContext* ctx,
              JSValueConst self,
              int argc,
              JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "isMap requires a path");
        }
        return JS_NewBool(ctx, Self(ctx, self)->IsMap(PathArg(ctx, argv[0])));
    });
}

JSValue SetBool(JSContext* ctx,
                JSValueConst self,
                int argc,
                JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx, "setBool requires a path and value");
        }
        return JS_NewBool(ctx,
                          SetValue(Self(ctx, self), PathArg(ctx, argv[0]),
                                   New<ConfigValue>(ToBool(ctx, argv[1]))));
    });
}

JSValue SetInt(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx, "setInt requires a path and value");
        }
        return JS_NewBool(ctx,
                          SetValue(Self(ctx, self), PathArg(ctx, argv[0]),
                                   New<ConfigValue>(ToInt32(ctx, argv[1]))));
    });
}

JSValue SetDouble(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx,
                                     "setDouble requires a path and value");
        }
        return JS_NewBool(ctx,
                          SetValue(Self(ctx, self), PathArg(ctx, argv[0]),
                                   New<ConfigValue>(ToDouble(ctx, argv[1]))));
    });
}

JSValue SetString(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx,
                                     "setString requires a path and value");
        }
        return JS_NewBool(ctx,
                          SetValue(Self(ctx, self), PathArg(ctx, argv[0]),
                                   New<ConfigValue>(ToString(ctx, argv[1]))));
    });
}

}  // namespace

void RegisterConfig(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"getBool", GetBool, 1},
        {"getInt", GetInt, 1},
        {"getDouble", GetDouble, 1},
        {"getString", GetString, 1},
        {"getListSize", GetListSize, 1},
        {"isNull", IsNull, 1},
        {"isValue", IsValue, 1},
        {"isList", IsList, 1},
        {"isMap", IsMap, 1},
        {"setBool", SetBool, 2},
        {"setInt", SetInt, 2},
        {"setDouble", SetDouble, 2},
        {"setString", SetString, 2},
    };
    DefineClass(ctx, "Config", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]));
    g_class_id = *class_id;
}

JSValue MakeConfig(JSContext* ctx, const Classes& classes, Config* config) {
    if (!config) {
        return JS_NULL;
    }
    Value object(ctx, WrapBorrowed(ctx, classes.config, config));
    CheckResult(ctx, object.get());
    return object.release();
}

}  // namespace js
}  // namespace rime
