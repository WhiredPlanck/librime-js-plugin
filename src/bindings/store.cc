#include "bindings/store.h"

#include <rime/service.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"

namespace rime {
namespace js {
namespace {

// The file is a JSON object carrying this version, so a later format can
// migrate instead of guessing what it found.
constexpr int32_t kFormatVersion = 1;

struct StoreState {
    std::filesystem::path path;
    // JSON text per key. Keeping text rather than a JSValue lets the state
    // outlive the runtime, and a value JSON cannot represent is rejected when
    // it is set rather than when the file is written.
    std::map<std::string, std::string> values;
};

using Store = std::shared_ptr<StoreState>;

// One store per file, process-wide: the components that share a name read and
// write the same map. The registry holds a weak reference, so the state (and
// its registry entry) goes away when the last handle does; the next open then
// reads the file the last handle wrote.
std::map<std::string, std::weak_ptr<StoreState>>& Registry() {
    static std::map<std::string, std::weak_ptr<StoreState>> registry;
    return registry;
}

Value ParseJson(JSContext* ctx,
                const std::string& text,
                const std::filesystem::path& path) {
    JSValue value =
        JS_ParseJSON(ctx, text.c_str(), text.size(), path.string().c_str());
    if (JS_IsException(value)) {
        ThrowPending(ctx);
    }
    return Value(ctx, value);
}

Value Stringify(JSContext* ctx, JSValueConst value) {
    JSValue text = JS_JSONStringify(ctx, value, JS_UNDEFINED, JS_UNDEFINED);
    if (JS_IsException(text)) {
        ThrowPending(ctx);
    }
    return Value(ctx, text);
}

std::string AtomText(JSContext* ctx, JSAtom atom) {
    size_t length = 0;
    const char* text = JS_AtomToCStringLen(ctx, &length, atom);
    if (!text) {
        ThrowPending(ctx);
    }
    std::string result(text, length);
    JS_FreeCString(ctx, text);
    return result;
}

// Owns the property table GetOwnPropertyNames fills, so a conversion that
// throws halfway does not leak its atoms.
struct PropertyNames {
    explicit PropertyNames(JSContext* context) : ctx(context) {}
    ~PropertyNames() {
        if (!names) {
            return;
        }
        for (uint32_t i = 0; i < count; ++i) {
            JS_FreeAtom(ctx, names[i].atom);
        }
        js_free(ctx, names);
    }

    JSContext* ctx;
    JSPropertyEnum* names = nullptr;
    uint32_t count = 0;
};

void Load(JSContext* ctx, StoreState* store) {
    std::ifstream input(store->path, std::ios::binary);
    if (!input) {
        std::error_code error;
        if (!std::filesystem::exists(store->path, error)) {
            return;  // no file yet
        }
        throw Exception("cannot read the store '" + store->path.string() + "'",
                        "");
    }
    const std::string text((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
    if (text.empty()) {
        return;
    }

    Value document;
    try {
        document = ParseJson(ctx, text, store->path);
    } catch (const Exception& error) {
        throw Exception("cannot read the store '" + store->path.string() +
                            "': " + error.what(),
                        error.stack());
    }
    if (!JS_IsObject(document.get())) {
        throw Exception(
            "the store '" + store->path.string() + "' is not an object", "");
    }
    Value version = GetProperty(ctx, document.get(), "version");
    if (ToInt32(ctx, version.get()) != kFormatVersion) {
        throw Exception("the store '" + store->path.string() +
                            "' has an unsupported version",
                        "");
    }
    Value values = GetProperty(ctx, document.get(), "values");
    if (!JS_IsObject(values.get())) {
        throw Exception(
            "the store '" + store->path.string() + "' has no values", "");
    }

    PropertyNames names(ctx);
    if (JS_GetOwnPropertyNames(ctx, &names.names, &names.count, values.get(),
                               JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
        ThrowPending(ctx);
    }
    for (uint32_t i = 0; i < names.count; ++i) {
        const std::string key = AtomText(ctx, names.names[i].atom);
        Value value = GetProperty(ctx, values.get(), names.names[i].atom);
        store->values[key] = ToString(ctx, Stringify(ctx, value.get()).get());
    }
}

void Save(JSContext* ctx, const StoreState* store) {
    Value document = NewObject(ctx);
    SetProperty(ctx, document.get(), "version",
                NewNumber(ctx, kFormatVersion).get());
    Value values = NewNullObject(ctx);
    for (const auto& [key, text] : store->values) {
        Value value = ParseJson(ctx, text, store->path);
        SetProperty(ctx, values.get(), key, value.get());
    }
    SetProperty(ctx, document.get(), "values", values.get());
    const std::string text =
        ToString(ctx, Stringify(ctx, document.get()).get());

    std::error_code error;
    std::filesystem::create_directories(store->path.parent_path(), error);
    const std::filesystem::path temporary = store->path.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            throw Exception(
                "cannot write the store '" + store->path.string() + "'", "");
        }
        output << text << '\n';
        if (!output) {
            throw Exception(
                "cannot write the store '" + store->path.string() + "'", "");
        }
    }
    std::filesystem::rename(temporary, store->path, error);
    if (error) {
        std::filesystem::remove(temporary, error);
        throw Exception(
            "cannot replace the store '" + store->path.string() + "'", "");
    }
}

Store Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<Store>(ctx, this_value, Bindings(ctx).store, "store");
}

JSValue Get(JSContext* ctx,
            JSValueConst self,
            int argc,
            JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "get requires a key");
        }
        const Store store = Self(ctx, self);
        const auto found = store->values.find(ToString(ctx, argv[0]));
        if (found == store->values.end()) {
            return JS_UNDEFINED;
        }
        // A copy: changing the result does not write the store.
        return ParseJson(ctx, found->second, store->path).release();
    });
}

JSValue Set(JSContext* ctx,
            JSValueConst self,
            int argc,
            JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx, "set requires a key and a value");
        }
        const Store store = Self(ctx, self);
        const std::string key = ToString(ctx, argv[0]);
        Value text = Stringify(ctx, argv[1]);
        if (JS_IsUndefined(text.get())) {
            JS_ThrowTypeError(ctx,
                              "a store value must be representable as JSON");
            ThrowPending(ctx);
        }
        store->values[key] = ToString(ctx, text.get());
        Save(ctx, store.get());
        return JS_UNDEFINED;
    });
}

JSValue Delete(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "delete requires a key");
        }
        const Store store = Self(ctx, self);
        const bool erased = store->values.erase(ToString(ctx, argv[0])) != 0;
        if (erased) {
            Save(ctx, store.get());
        }
        return JS_NewBool(ctx, erased);
    });
}

JSValue Keys(JSContext* ctx,
             JSValueConst self,
             int /*argc*/,
             JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        Value result = NewArray(ctx);
        uint32_t index = 0;
        for (const auto& entry : Self(ctx, self)->values) {
            Value value = NewString(ctx, entry.first);
            SetElement(ctx, result.get(), index++, value.get());
        }
        return result.release();
    });
}

JSValue Entries(JSContext* ctx,
                JSValueConst self,
                int /*argc*/,
                JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        const Store store = Self(ctx, self);
        Value result = NewNullObject(ctx);
        for (const auto& [key, text] : store->values) {
            Value value = ParseJson(ctx, text, store->path);
            SetProperty(ctx, result.get(), key, value.get());
        }
        return result.release();
    });
}

JSValue Clear(JSContext* ctx,
              JSValueConst self,
              int /*argc*/,
              JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        const Store store = Self(ctx, self);
        store->values.clear();
        Save(ctx, store.get());
        return JS_UNDEFINED;
    });
}

}  // namespace

void DestroyStore(JSRuntime* runtime, JSValue value) {
    delete static_cast<Handle<Store>*>(
        JS_GetOpaque(value, Bindings(runtime).store));
}

void RegisterStore(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"get", Get, 1},   {"set", Set, 2},         {"delete", Delete, 1},
        {"keys", Keys, 0}, {"entries", Entries, 0}, {"clear", Clear, 0},
    };
    DefineClass(ctx, "Store", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyStore);
}

JSValue MakeStore(JSContext* ctx,
                  const Classes& classes,
                  const std::string& name) {
    const std::filesystem::path file(name);
    if (name.empty() || file.filename() != file) {
        throw Exception("store name must be a plain file name", "");
    }
    const std::filesystem::path path =
        Service::instance().deployer().user_data_dir / "js-store" /
        (name + ".json");

    Store store;
    auto& registry = Registry();
    const auto found = registry.find(path.string());
    if (found != registry.end())
        store = found->second.lock();
    if (!store) {
        store = std::make_shared<StoreState>();
        store->path = path;
        Load(ctx, store.get());
        registry[path.string()] = store;
    }
    return WrapHandle(ctx, classes.store, store,
                      Runtime::From(ctx)->calls().FrameLease(), "store")
        .release();
}

JSValue StoreFactory(JSContext* ctx,
                     JSValueConst /*this_value*/,
                     int argc,
                     JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "store requires a name");
        }
        return MakeStore(ctx, Bindings(ctx), ToString(ctx, argv[0]));
    });
}

}  // namespace js
}  // namespace rime
