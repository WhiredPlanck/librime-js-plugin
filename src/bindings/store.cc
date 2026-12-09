#include "bindings/store.h"

#include <rime/service.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>

#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"

namespace rime {
namespace js {
namespace {

struct StoreState {
    std::filesystem::path path;
    std::map<std::string, std::string> values;
};

std::string Escape(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (char ch : text) {
        switch (ch) {
            case '\\':
                result += "\\\\";
                break;
            case '\n':
                result += "\\n";
                break;
            case '\t':
                result += "\\t";
                break;
            default:
                result += ch;
                break;
        }
    }
    return result;
}

std::string Unescape(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 == text.size()) {
            result += text[i];
            continue;
        }
        ++i;
        switch (text[i]) {
            case 'n':
                result += '\n';
                break;
            case 't':
                result += '\t';
                break;
            default:
                result += text[i];
                break;
        }
    }
    return result;
}

void Load(StoreState* store) {
    std::ifstream input(store->path);
    std::string line;
    while (std::getline(input, line)) {
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) {
            continue;
        }
        store->values[Unescape(line.substr(0, tab))] =
            Unescape(line.substr(tab + 1));
    }
}

void Save(const StoreState* store) {
    std::error_code error;
    std::filesystem::create_directories(store->path.parent_path(), error);
    const std::filesystem::path temporary = store->path.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::trunc);
        if (!output) {
            throw Exception(
                "cannot write the store '" + store->path.string() + "'", "");
        }
        for (const auto& [key, value] : store->values) {
            output << Escape(key) << '\t' << Escape(value) << '\n';
        }
    }
    std::filesystem::rename(temporary, store->path, error);
    if (error) {
        std::filesystem::remove(temporary, error);
        throw Exception(
            "cannot replace the store '" + store->path.string() + "'", "");
    }
}

StoreState* Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<StoreState*>(ctx, this_value, Bindings(ctx).store,
                                     "store");
}

JSValue Get(JSContext* ctx,
            JSValueConst self,
            int argc,
            JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "get requires a key");
        }
        StoreState* store = Self(ctx, self);
        const auto found = store->values.find(ToString(ctx, argv[0]));
        if (found == store->values.end()) {
            return JS_UNDEFINED;
        }
        return NewString(ctx, found->second).release();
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
        StoreState* store = Self(ctx, self);
        store->values[ToString(ctx, argv[0])] = ToString(ctx, argv[1]);
        Save(store);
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
        StoreState* store = Self(ctx, self);
        const bool erased = store->values.erase(ToString(ctx, argv[0])) != 0;
        if (erased) {
            Save(store);
        }
        return JS_NewBool(ctx, erased);
    });
}

JSValue Entries(JSContext* ctx,
                JSValueConst self,
                int /*argc*/,
                JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        Value result = NewObject(ctx);
        for (const auto& [key, value] : Self(ctx, self)->values) {
            SetProperty(ctx, result.get(), key.c_str(),
                        NewString(ctx, value).get());
        }
        return result.release();
    });
}

JSValue Clear(JSContext* ctx,
              JSValueConst self,
              int /*argc*/,
              JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        StoreState* store = Self(ctx, self);
        store->values.clear();
        Save(store);
        return JS_UNDEFINED;
    });
}

}  // namespace

void DestroyStore(JSRuntime* runtime, JSValue value) {
    auto* handle = static_cast<Handle<StoreState*>*>(
        JS_GetOpaque(value, Bindings(runtime).store));
    if (handle) {
        delete handle->value;
        delete handle;
    }
}

void RegisterStore(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"get", Get, 1},         {"set", Set, 2},     {"delete", Delete, 1},
        {"entries", Entries, 0}, {"clear", Clear, 0},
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
    auto* store = new StoreState;
    store->path = Service::instance().deployer().user_data_dir / "js-store" /
                  (name + ".txt");
    Load(store);
    try {
        return WrapHandle(ctx, classes.store, store,
                          Runtime::From(ctx)->calls().FrameLease(), "store")
            .release();
    } catch (...) {
        delete store;
        throw;
    }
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