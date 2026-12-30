#include "bindings/user_dictionary.h"

#include <rime/dict/dictionary.h>
#include <rime/dict/user_dictionary.h>
#include <rime/dict/vocabulary.h>
#include <rime/engine.h>

#include <memory>
#include <sstream>
#include <string>
#include <utility>

#include "bindings/handle.h"
#include "bindings/learnable_candidate.h"
#include "bindings/rime_module.h"
#include "compat/rime.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"

namespace rime {
namespace js {
namespace {

struct UserDictionaryState {
    an<rime::UserDictionary> user;
    Engine* engine = nullptr;
    std::string name_space;
    an<Dictionary> dictionary;
    bool looked_up_dictionary = false;
    std::unique_ptr<compat::DictionaryCodec> codec;
    bool looked_up_codec = false;
};

using UserDictionaryHandle = std::shared_ptr<UserDictionaryState>;

UserDictionaryHandle MakeState(an<rime::UserDictionary> user,
                               Engine* engine = nullptr,
                               std::string name_space = {}) {
    auto state = std::make_shared<UserDictionaryState>();
    state->user = std::move(user);
    state->engine = engine;
    state->name_space = std::move(name_space);
    return state;
}

UserDictionaryHandle Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<UserDictionaryHandle>(
        ctx, this_value, Bindings(ctx).user_dictionary, "userDictionary");
}

const an<Dictionary>& DictionaryFor(const UserDictionaryHandle& state) {
    if (!state->looked_up_dictionary) {
        state->looked_up_dictionary = true;
        state->dictionary =
            state->engine
                ? compat::TryOpenDictionary(state->engine, state->name_space)
                : compat::TryOpenDictionary(state->user->name());
    }
    return state->dictionary;
}

const compat::DictionaryCodec& CodecFor(const UserDictionaryHandle& state) {
    if (!state->looked_up_codec) {
        state->looked_up_codec = true;
        state->codec =
            std::make_unique<compat::DictionaryCodec>(DictionaryFor(state));
    }
    return *state->codec;
}

Value EntryToValue(JSContext* ctx, const an<DictEntry>& entry) {
    Value object = NewObject(ctx);
    SetProperty(ctx, object.get(), "text", NewString(ctx, entry->text).get());
    SetProperty(ctx, object.get(), "comment",
                NewString(ctx, entry->comment).get());
    SetProperty(ctx, object.get(), "preedit",
                NewString(ctx, entry->preedit).get());
    SetProperty(ctx, object.get(), "customCode",
                NewString(ctx, entry->custom_code).get());
    SetProperty(ctx, object.get(), "weight",
                NewNumber(ctx, entry->weight).get());
    Value spellings = NewArray(ctx);
    std::istringstream tokens(entry->custom_code);
    std::string token;
    uint32_t index = 0;
    while (tokens >> token) {
        SetElement(ctx, spellings.get(), index++, NewString(ctx, token).get());
    }
    SetProperty(ctx, object.get(), "spellings", spellings.get());
    SetProperty(ctx, object.get(), "commitCount",
                NewNumber(ctx, static_cast<double>(entry->commit_count)).get());
    return object;
}

DictEntry EntryFromValue(JSContext* ctx, JSValueConst value) {
    if (!JS_IsObject(value)) {
        throw Exception("learn() requires an entry object", "");
    }
    const Value text = GetProperty(ctx, value, "text");
    if (!JS_IsString(text.get())) {
        throw Exception("learn() requires a text string", "");
    }
    const Value custom = GetProperty(ctx, value, "customCode");
    if (!JS_IsString(custom.get())) {
        throw Exception("learn() requires a customCode string", "");
    }
    DictEntry entry;
    entry.text = ToString(ctx, text.get());
    entry.custom_code = ToString(ctx, custom.get());
    return entry;
}

JSValue Lookup(JSContext* ctx,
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

        UserDictEntryIterator iterator;
        Self(ctx, self)->user->LookupWords(&iterator, ToString(ctx, argv[0]),
                                           predictive, limit);
        Value result = NewArray(ctx);
        uint32_t index = 0;
        while (iterator.Peek()) {
            Value object = EntryToValue(ctx, iterator.Peek());
            SetElement(ctx, result.get(), index++, object.get());
            iterator.Next();
        }
        return result.release();
    });
}

JSValue Learn(JSContext* ctx,
              JSValueConst self,
              int argc,
              JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "learn requires an entry");
        }
        DictEntry entry = EntryFromValue(ctx, argv[0]);
        int32_t commits = 1;
        if (argc > 1) {
            commits = ToInt32(ctx, argv[1]);
        }
        return JS_NewBool(ctx,
                          Self(ctx, self)->user->UpdateEntry(entry, commits));
    });
}

JSValue Forget(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "forget requires an entry");
        }
        DictEntry entry = EntryFromValue(ctx, argv[0]);
        return JS_NewBool(ctx, Self(ctx, self)->user->UpdateEntry(entry, -1));
    });
}

JSValue Candidate(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "candidate requires a spec object");
        }
        const UserDictionaryHandle user = Self(ctx, self);
        return MakeLearnableCandidate(ctx, Bindings(ctx).learnable_candidate,
                                      user->user->name(), argv[0],
                                      CodecFor(user))
            .release();
    });
}

JSValue Reload(JSContext* ctx,
               JSValueConst self,
               int /*argc*/,
               JSValueConst* /*argv*/) noexcept {
    return Guard(
        ctx, [&] { return JS_NewBool(ctx, Self(ctx, self)->user->Reload()); });
}

}  // namespace

void RegisterUserDictionary(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"lookup", Lookup, 2}, {"learn", Learn, 2},
        {"forget", Forget, 1}, {"candidate", Candidate, 1},
        {"reload", Reload, 0},
    };
    DefineClass(ctx, "UserDictionary", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]),
                DestroyHandle<UserDictionaryHandle>);
}

JSValue MakeUserDictionary(JSContext* ctx,
                           const Classes& classes,
                           const std::string& name) {
    try {
        return WrapHandle(ctx, classes.user_dictionary,
                          MakeState(compat::OpenUserDictionary(name)),
                          Runtime::From(ctx)->calls().FrameLease(),
                          "userDictionary")
            .release();
    } catch (const std::exception& error) {
        throw Exception(error.what(), "");
    }
}

JSValue MakeUserDictionary(JSContext* ctx,
                           const Classes& classes,
                           Engine* engine,
                           const std::string& name_space) {
    try {
        return WrapHandle(
                   ctx, classes.user_dictionary,
                   MakeState(compat::OpenUserDictionary(engine, name_space),
                             engine, name_space),
                   Runtime::From(ctx)->calls().FrameLease(), "userDictionary")
            .release();
    } catch (const std::exception& error) {
        throw Exception(error.what(), "");
    }
}

JSValue UserDictionaryFactory(JSContext* ctx,
                              JSValueConst /*this_value*/,
                              int argc,
                              JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(
                ctx, "userDictionary requires a name or an engine");
        }
        if (JS_IsObject(argv[0])) {
            Engine* engine = UnwrapHandle<Engine*>(
                ctx, argv[0], Bindings(ctx).engine, "engine");
            std::string name_space = "translator";
            if (argc > 1) {
                if (!JS_IsObject(argv[1])) {
                    return JS_ThrowTypeError(
                        ctx, "userDictionary options must be an object");
                }
                const Value option = GetProperty(ctx, argv[1], "namespace");
                if (!JS_IsUndefined(option.get()) && !JS_IsNull(option.get())) {
                    name_space = ToString(ctx, option.get());
                }
            }
            return MakeUserDictionary(ctx, Bindings(ctx), engine, name_space);
        }
        if (!JS_IsString(argv[0])) {
            return JS_ThrowTypeError(
                ctx, "userDictionary requires a name or an engine");
        }
        return MakeUserDictionary(ctx, Bindings(ctx), ToString(ctx, argv[0]));
    });
}

}  // namespace js
}  // namespace rime
