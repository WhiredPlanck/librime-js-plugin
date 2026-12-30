#include "bindings/rime_module.h"

#include <rime/config.h>
#include <rime_api.h>

#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "bindings/handle.h"
#include "compat/config.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

struct ConfigState {
    an<Config> owned;
    Config* config = nullptr;
    path file;
};

using ConfigHandle = std::shared_ptr<ConfigState>;

ConfigHandle BorrowedState(Config* config) {
    auto state = std::make_shared<ConfigState>();
    state->config = config;
    return state;
}

ConfigHandle OwnedState(an<Config> config, path file = {}) {
    auto state = std::make_shared<ConfigState>();
    state->owned = std::move(config);
    state->config = state->owned.get();
    state->file = std::move(file);
    return state;
}

ConfigHandle State(JSContext* ctx, JSValueConst this_value) {
    const Classes& classes = Bindings(ctx);
    const JSClassID class_id = JS_GetClassID(this_value);
    if (class_id == classes.config) {
        return UnwrapHandle<ConfigHandle>(ctx, this_value, classes.config,
                                          "config");
    }
    if (class_id == classes.config_file) {
        return UnwrapHandle<ConfigHandle>(ctx, this_value, classes.config_file,
                                          "configFile");
    }
    return UnwrapHandle<ConfigHandle>(ctx, this_value, classes.config,
                                      "config");
}

Config* Self(JSContext* ctx, JSValueConst this_value) {
    return State(ctx, this_value)->config;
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
    size_t value = 0;
    for (; *digits; ++digits) {
        const size_t digit = static_cast<size_t>(*digits - '0');
        if (value > (std::numeric_limits<size_t>::max() - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    *index = value;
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

constexpr uint32_t kMaxCollectionLength = 65536;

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

// A node found by path, together with the path rime itself would write for it:
// list entries spelled "@0" rather than "0". The canonical path is needed to
// read a map, because enumeration goes through rime's own walker.
struct Located {
    an<ConfigItem> item;
    std::string path;
};

// Config keeps its tree behind a protected accessor, but the public conversion
// on ConfigItemRef is inline and reaches it through the vtable, so no
// unexported symbol is involved. Node lookup then uses Get() and GetAt(), both
// of which a shared rime exports.
Located Lookup(const Config& config, const std::string& path) {
    an<ConfigItem> item = static_cast<const ConfigItemRef&>(config);
    std::string canonical;
    if (path.empty()) {
        return {item, canonical};
    }
    size_t at = 0;
    while (item) {
        const size_t slash = path.find('/', at);
        std::string key =
            path.substr(at, slash == std::string::npos ? slash : slash - at);
        if (item->type() == ConfigItem::kMap) {
            item = As<ConfigMap>(item)->Get(key);
        } else if (item->type() == ConfigItem::kList) {
            size_t index = 0;
            if (!ListIndex(key, &index)) {
                return {};
            }
            item = As<ConfigList>(item)->GetAt(index);
            key = "@" + std::to_string(index);
        } else {
            return {};
        }
        if (!item) {
            return {};
        }
        if (!canonical.empty()) {
            canonical += '/';
        }
        canonical += key;
        if (slash == std::string::npos) {
            return {item, canonical};
        }
        at = slash + 1;
    }
    return {};
}

Value ItemToValue(JSContext* ctx,
                  Config* root,
                  const std::string& path,
                  const an<ConfigItem>& item);

std::string ChildPath(const std::string& path, const std::string& key) {
    return path.empty() ? key : path + "/" + key;
}

Value ListToValue(JSContext* ctx,
                  Config* root,
                  const std::string& path,
                  const an<ConfigList>& list) {
    Value array = NewArray(ctx);
    for (size_t index = 0; index < list->size(); ++index) {
        Value element =
            ItemToValue(ctx, root, ChildPath(path, "@" + std::to_string(index)),
                        list->GetAt(index));
        SetElement(ctx, array.get(), static_cast<uint32_t>(index),
                   element.get());
    }
    return array;
}

// A map cannot be walked through the C++ API: ConfigMap::begin()/end() are not
// exported from a shared rime. The C API's config_begin_map() does the same
// walk inside rime, so reading a map needs no unexported symbol. Keys are
// collected before any value is converted, which closes the iterator even when
// a conversion throws.
Value MapToValue(JSContext* ctx,
                 Config* root,
                 const std::string& path,
                 const an<ConfigMap>& map) {
    RimeConfig handle = {};
    handle.ptr = root;
    const RimeApi* api = rime_get_api();
    if (!api || !api->config_begin_map || !api->config_next ||
        !api->config_end) {
        throw Exception{"rime has no config map iterator", ""};
    }
    RimeConfigIterator iterator = {};
    if (!api->config_begin_map(&iterator, &handle, path.c_str())) {
        throw Exception{"cannot read the map at '" + path + "'", ""};
    }
    std::vector<std::string> keys;
    while (api->config_next(&iterator)) {
        keys.emplace_back(iterator.key);
    }
    api->config_end(&iterator);

    Value object = NewObject(ctx);
    for (const std::string& key : keys) {
        Value value =
            ItemToValue(ctx, root, ChildPath(path, key), map->Get(key));
        SetProperty(ctx, object.get(), key.c_str(), value.get());
    }
    return object;
}

Value ItemToValue(JSContext* ctx,
                  Config* root,
                  const std::string& path,
                  const an<ConfigItem>& item) {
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
            return ListToValue(ctx, root, path, As<ConfigList>(item));
        case ConfigItem::kMap:
            return MapToValue(ctx, root, path, As<ConfigMap>(item));
    }
    return Value(ctx, JS_UNDEFINED);
}

struct PropertyNames {
    JSContext* ctx = nullptr;
    JSPropertyEnum* names = nullptr;
    uint32_t count = 0;

    ~PropertyNames() {
        if (names) {
            JS_FreePropertyEnum(ctx, names, count);
        }
    }
};

struct OwnedCString {
    JSContext* ctx = nullptr;
    const char* text = nullptr;

    ~OwnedCString() {
        if (text) {
            JS_FreeCString(ctx, text);
        }
    }
};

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
        const Value size = GetProperty(ctx, value, "length");
        const double length_value = ToDouble(ctx, size.get());
        if (!std::isfinite(length_value) || length_value < 0 ||
            length_value > kMaxCollectionLength ||
            std::floor(length_value) != length_value) {
            throw Exception{"config array is too large", ""};
        }
        const uint32_t length = static_cast<uint32_t>(length_value);
        an<ConfigList> list = New<ConfigList>();
        for (uint32_t index = 0; index < length; ++index) {
            Value element = GetElement(ctx, value, index);
            list->Append(ValueToItem(ctx, element.get()));
        }
        return list;
    }
    if (JS_IsObject(value)) {
        an<ConfigMap> map = New<ConfigMap>();
        PropertyNames names{ctx};
        if (JS_GetOwnPropertyNames(ctx, &names.names, &names.count, value,
                                   JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
            ThrowPending(ctx);
        }
        if (names.count > kMaxCollectionLength) {
            throw Exception{"config object has too many keys", ""};
        }
        for (uint32_t index = 0; index < names.count; ++index) {
            const char* raw = JS_AtomToCString(ctx, names.names[index].atom);
            if (!raw) {
                ThrowPending(ctx);
            }
            OwnedCString key{ctx, raw};
            Value element = GetProperty(ctx, value, names.names[index].atom);
            map->Set(key.text, ValueToItem(ctx, element.get()));
        }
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
        Config* config = Self(ctx, self);
        const Located located = Lookup(*config, PathArg(ctx, argv[0]));
        return ItemToValue(ctx, config, located.path, located.item).release();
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

// The four setters build the ConfigValue and write it through SetItem. The
// typed Config::SetBool and SetDouble are not exported from a shared rime, and
// SetString is exported only for its const char* overload, so SetItem is the
// one path that links on Windows while keeping the value's type.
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

JSValue Save(JSContext* ctx,
             JSValueConst self,
             int /*argc*/,
             JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        const ConfigHandle state = State(ctx, self);
        if (state->file.empty()) {
            return JS_ThrowTypeError(ctx, "save requires a configFile");
        }
        try {
            return JS_NewBool(
                ctx, compat::SaveConfigFile(*state->config, state->file));
        } catch (const std::exception& error) {
            throw Exception(error.what(), "");
        }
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
                sizeof(kMethods) / sizeof(kMethods[0]),
                DestroyHandle<ConfigHandle>);
}

void RegisterConfigFile(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"save", Save, 0},
    };
    DefineClass(ctx, "ConfigFile", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]),
                DestroyHandle<ConfigHandle>);
    SetClassParent(ctx, *class_id, Bindings(ctx).config);
}

JSValue MakeConfig(JSContext* ctx,
                   const Classes& classes,
                   Config* config,
                   LeaseRef lease) {
    if (!config) {
        return JS_NULL;
    }
    return WrapHandle(ctx, classes.config, BorrowedState(config),
                      std::move(lease), "config")
        .release();
}

JSValue MakeOwnedConfig(JSContext* ctx,
                        const Classes& classes,
                        an<Config> config,
                        LeaseRef lease) {
    if (!config) {
        return JS_NULL;
    }
    return WrapHandle(ctx, classes.config, OwnedState(std::move(config)),
                      std::move(lease), "config")
        .release();
}

JSValue ConfigFileFactory(JSContext* ctx,
                          JSValueConst /*this_value*/,
                          int argc,
                          JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "configFile requires a file name");
        }
        const std::string file = ToString(ctx, argv[0]);
        if (file.empty()) {
            return JS_ThrowTypeError(ctx, "configFile requires a file name");
        }
        try {
            compat::ConfigFile opened = compat::OpenConfigFile(file);
            return WrapHandle(ctx, Bindings(ctx).config_file,
                              OwnedState(std::move(opened.config),
                                         std::move(opened.file)),
                              Runtime::From(ctx)->calls().FrameLease(),
                              "configFile")
                .release();
        } catch (const std::exception& error) {
            throw Exception(error.what(), "");
        }
    });
}

}  // namespace js
}  // namespace rime
