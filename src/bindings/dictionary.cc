#include "bindings/dictionary.h"

#include <rime/dict/dictionary.h>
#include <rime/dict/vocabulary.h>

#include <string>
#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "compat/rime.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"

namespace rime {
namespace js {
namespace {

using Lookup = an<Dictionary>;

Lookup Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<Lookup>(ctx, this_value, Bindings(ctx).dictionary,
                                "dictionary");
}

JSValue LookupWords(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "lookup requires a code");
        }
        bool predictive = false;
        size_t limit = 0;
        if (argc > 1 && JS_IsObject(argv[1])) {
            const Value flag = GetProperty(ctx, argv[1], "predictive");
            predictive = !JS_IsUndefined(flag.get()) && ToBool(ctx, flag.get());
            const Value size = GetProperty(ctx, argv[1], "limit");
            if (!JS_IsUndefined(size.get())) {
                const int32_t number = ToInt32(ctx, size.get());
                limit = number < 0 ? 0 : static_cast<size_t>(number);
            }
        }

        DictEntryIterator iterator;
        Self(ctx, self)->LookupWords(&iterator, ToString(ctx, argv[0]),
                                     predictive, limit);
        Value result = NewArray(ctx);
        uint32_t index = 0;
        while (iterator.Peek()) {
            const an<DictEntry> entry = iterator.Peek();
            Value object = NewObject(ctx);
            SetProperty(ctx, object.get(), "text",
                        NewString(ctx, entry->text).get());
            SetProperty(ctx, object.get(), "comment",
                        NewString(ctx, entry->comment).get());
            SetProperty(ctx, object.get(), "preedit",
                        NewString(ctx, entry->preedit).get());
            SetProperty(ctx, object.get(), "weight",
                        NewNumber(ctx, entry->weight).get());
            SetElement(ctx, result.get(), index++, object.get());
            iterator.Next();
        }
        return result.release();
    });
}

}  // namespace

void RegisterDictionary(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"lookup", LookupWords, 2},
    };
    DefineClass(ctx, "Dictionary", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyHandle<Lookup>);
}

JSValue MakeDictionary(JSContext* ctx,
                       const Classes& classes,
                       const std::string& name) {
    try {
        return WrapHandle(ctx, classes.dictionary, compat::OpenDictionary(name),
                          Runtime::From(ctx)->calls().FrameLease(),
                          "dictionary")
            .release();
    } catch (const std::exception& error) {
        throw Exception(error.what(), "");
    }
}

JSValue MakeDictionary(JSContext* ctx,
                       const Classes& classes,
                       Engine* engine,
                       const std::string& name_space) {
    try {
        return WrapHandle(ctx, classes.dictionary,
                          compat::OpenDictionary(engine, name_space),
                          Runtime::From(ctx)->calls().FrameLease(),
                          "dictionary")
            .release();
    } catch (const std::exception& error) {
        throw Exception(error.what(), "");
    }
}

JSValue DictionaryFactory(JSContext* ctx,
                          JSValueConst /*this_value*/,
                          int argc,
                          JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx,
                                     "dictionary requires a name or an engine");
        }
        if (JS_IsObject(argv[0])) {
            Engine* engine = UnwrapHandle<Engine*>(
                ctx, argv[0], Bindings(ctx).engine, "engine");
            std::string name_space = "translator";
            if (argc > 1) {
                if (!JS_IsObject(argv[1])) {
                    return JS_ThrowTypeError(
                        ctx, "dictionary options must be an object");
                }
                const Value option = GetProperty(ctx, argv[1], "namespace");
                if (!JS_IsUndefined(option.get()) && !JS_IsNull(option.get())) {
                    name_space = ToString(ctx, option.get());
                }
            }
            return MakeDictionary(ctx, Bindings(ctx), engine, name_space);
        }
        if (!JS_IsString(argv[0])) {
            return JS_ThrowTypeError(ctx,
                                     "dictionary requires a name or an engine");
        }
        return MakeDictionary(ctx, Bindings(ctx), ToString(ctx, argv[0]));
    });
}

}  // namespace js
}  // namespace rime