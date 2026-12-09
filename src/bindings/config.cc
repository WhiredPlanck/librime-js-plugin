#include "bindings/rime_module.h"

#include <rime/config.h>

#include <cmath>
#include <cstdlib>

#include "bindings/handle.h"
#include "lib/js/class.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

Config* Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<Config*>(ctx, this_value, Bindings(ctx).config,
                                 "config");
}

std::string PathArg(JSContext* ctx, JSValueConst value) {
    return ToString(ctx, value);
}

bool IsDigits(const char* text) {
    if (!*text) {
        return false;
    }
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') {
            return false;
        }
    }
    return true;
}

// rime writes a list index as "@3" in a config path, and its own getters only
// accept that spelling. A bare integer is accepted here as well, because it is
// what a script author reaching for an array writes; both name the same entry.
bool ListIndex(const std::string& key, size_t* index) {
    const char* digits = key.c_str();
    if (*digits == '@') {
        ++digits;
    }
    if (!IsDigits(digits)) {
        return false;
    }
    *index = static_cast<size_t>(std::strtoul(digits, nullptr, 10));
    return true;
}

// True for "12" and "1.5", false for "0012" and "1.5.6": a leading zero is how
// a config author keeps a number-looking value a string.
bool IsNumberText(const std::string& text) {
    const char* digits = text.c_str();
    if (*digits == '-') {
        ++digits;
    }
    const char* dot = std::strchr(digits, '.');
    if (!dot) {
        return IsDigits(digits) && (digits[0] != '0' || digits[1] == '\0');
    }
    const std::string whole(digits, dot - digits);
    return (whole.empty() || (IsDigits(whole.c_str()) &&
                              (whole[0] != '0' || whole.size() == 1))) &&
           IsDigits(dot + 1);
}

// A scalar in the config carries no type of its own: rime stores the text and
// lets the caller interpret it. Read it back as a boolean or a number when the
// text is unambiguously one, and as a string otherwise.
JSValue ScalarToValue(JSContext* ctx, const std::string& text) {
    if (text == "true") {
        return JS_TRUE;
    }
    if (text == "false") {
        return JS_FALSE;
    }
    if (IsNumberText(text)) {
        return JS_NewFloat64(ctx, std::strtod(text.c_str(), nullptr));
    }
    return NewString(ctx, text).release();
}

// Config keeps its tree behind a protected accessor, but the public conversion
// on ConfigItemRef is inline and reaches it through the vtable, so no
// unexported symbol is involved. Node lookup then uses Get() and GetAt(), both
// of which a shared rime exports.
an<ConfigItem> Lookup(const Config& config, const std::string& path) {
    an<ConfigItem> item = static_cast<const ConfigItemRef&>(config);
    if (path.empty()) {
        return item;
    }
    size_t at = 0;
    while (item) {
        if (item->type() == ConfigItem::kMap) {
            const size_t slash = path.find('/', at);
            item = As<ConfigMap>(item)->Get(path.substr(
                at, slash == std::string::npos ? slash : slash - at));
            if (slash == std::string::npos) {
                return item;
            }
            at = slash + 1;
        } else if (item->type() == ConfigItem::kList) {
            const size_t slash = path.find('/', at);
            const std::string key = path.substr(
                at, slash == std::string::npos ? slash : slash - at);
            size_t index = 0;
            if (!ListIndex(key, &index)) {
                return nullptr;
            }
            item = As<ConfigList>(item)->GetAt(index);
            if (slash == std::string::npos) {
                return item;
            }
            at = slash + 1;
        } else {
            return nullptr;
        }
    }
    return nullptr;
}

Value ItemToValue(JSContext* ctx, const an<ConfigItem>& item);

Value ListToValue(JSContext* ctx, const an<ConfigList>& list) {
    Value array = NewArray(ctx);
    for (size_t index = 0; index < list->size(); ++index) {
        Value element = ItemToValue(ctx, list->GetAt(index));
        SetElement(ctx, array.get(), static_cast<uint32_t>(index),
                   element.get());
    }
    return array;
}

Value ItemToValue(JSContext* ctx, const an<ConfigItem>& item) {
    if (!item) {
        return Value(ctx, JS_UNDEFINED);
    }
    switch (item->type()) {
        case ConfigItem::kNull:
            return Value(ctx, JS_NULL);
        case ConfigItem::kScalar:
            if (item->empty()) {
                return Value(ctx, JS_NULL);
            }
            return Value(ctx, ScalarToValue(ctx, As<ConfigValue>(item)->str()));
        case ConfigItem::kList:
            return ListToValue(ctx, As<ConfigList>(item));
        case ConfigItem::kMap:
            // Enumerating a map needs ConfigMap::begin(), which rime does not
            // export from a shared library. Its entries are still reachable by
            // path, so a script reads them one at a time instead.
            throw Exception{
                "config.get() cannot read a map; read its entries by path", ""};
    }
    return Value(ctx, JS_UNDEFINED);
}

an<ConfigItem> ValueToItem(JSContext* ctx, JSValueConst value) {
    if (JS_IsNull(value) || JS_IsUndefined(value)) {
        return nullptr;
    }
    if (JS_IsBool(value)) {
        return New<ConfigValue>(ToBool(ctx, value));
    }
    if (JS_IsNumber(value)) {
        double number = ToDouble(ctx, value);
        if (number == std::floor(number) && std::abs(number) < 2147483648.0) {
            return New<ConfigValue>(static_cast<int>(number));
        }
        return New<ConfigValue>(number);
    }
    if (JS_IsString(value)) {
        return New<ConfigValue>(ToString(ctx, value));
    }
    if (JS_IsArray(value)) {
        an<ConfigList> list = New<ConfigList>();
        uint32_t length = 0;
        if (const Value size = GetProperty(ctx, value, "length");
            !size.empty()) {
            length = static_cast<uint32_t>(ToDouble(ctx, size.get()));
        }
        for (uint32_t index = 0; index < length; ++index) {
            Value element = GetElement(ctx, value, index);
            list->Append(ValueToItem(ctx, element.get()));
        }
        return list;
    }
    if (JS_IsObject(value)) {
        an<ConfigMap> map = New<ConfigMap>();
        JSPropertyEnum* names = nullptr;
        uint32_t count = 0;
        if (JS_GetOwnPropertyNames(ctx, &names, &count, value,
                                   JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
            ThrowPending(ctx);
        }
        for (uint32_t index = 0; index < count; ++index) {
            const char* key = JS_AtomToCString(ctx, names[index].atom);
            if (!key) {
                JS_FreePropertyEnum(ctx, names, count);
                ThrowPending(ctx);
            }
            Value element = GetProperty(ctx, value, names[index].atom);
            map->Set(key, ValueToItem(ctx, element.get()));
            JS_FreeCString(ctx, key);
        }
        JS_FreePropertyEnum(ctx, names, count);
        return map;
    }
    throw Exception{
        "config.set() takes a boolean, a number, a string, an "
        "array, an object or null",
        ""};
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

JSValue Get(JSContext* ctx,
            JSValueConst self,
            int argc,
            JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "get requires a path");
        }
        return ItemToValue(ctx, Lookup(*Self(ctx, self), PathArg(ctx, argv[0])))
            .release();
    });
}

JSValue Set(JSContext* ctx,
            JSValueConst self,
            int argc,
            JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx, "set requires a path and value");
        }
        return JS_NewBool(ctx,
                          Self(ctx, self)->SetItem(PathArg(ctx, argv[0]),
                                                   ValueToItem(ctx, argv[1])));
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

// The four setters below build the ConfigValue and write it through SetItem
// instead of calling Config::SetBool, SetDouble or SetString. Those forward to
// SetItem as well, but are not exported from a shared librime, so a plugin
// that links against rime.lib would not find them on Windows.
JSValue SetBool(JSContext* ctx,
                JSValueConst self,
                int argc,
                JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx, "setBool requires a path and value");
        }
        return JS_NewBool(ctx, Self(ctx, self)->SetItem(
                                   PathArg(ctx, argv[0]),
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
        return JS_NewBool(ctx, Self(ctx, self)->SetItem(
                                   PathArg(ctx, argv[0]),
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
        return JS_NewBool(ctx, Self(ctx, self)->SetItem(
                                   PathArg(ctx, argv[0]),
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
        return JS_NewBool(ctx, Self(ctx, self)->SetItem(
                                   PathArg(ctx, argv[0]),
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
        {"get", Get, 1},
        {"getListSize", GetListSize, 1},
        {"isNull", IsNull, 1},
        {"isValue", IsValue, 1},
        {"isList", IsList, 1},
        {"isMap", IsMap, 1},
        {"setBool", SetBool, 2},
        {"setInt", SetInt, 2},
        {"setDouble", SetDouble, 2},
        {"setString", SetString, 2},
        {"set", Set, 2},
    };
    DefineClass(ctx, "Config", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyHandle<Config*>);
}

JSValue MakeConfig(JSContext* ctx,
                   const Classes& classes,
                   Config* config,
                   LeaseRef lease) {
    if (!config) {
        return JS_NULL;
    }
    return WrapHandle(ctx, classes.config, config, std::move(lease), "config")
        .release();
}

}  // namespace js
}  // namespace rime
