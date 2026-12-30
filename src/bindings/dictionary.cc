#include "bindings/dictionary.h"

#include <rime/candidate.h>
#include <rime/dict/dictionary.h>
#include <rime/dict/vocabulary.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "bindings/candidate_view.h"
#include "bindings/handle.h"
#include "bindings/learnable_candidate.h"
#include "bindings/rime_module.h"
#include "compat/candidate.h"
#include "compat/rime.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"

namespace rime {
namespace js {
namespace {

struct DictionaryState {
    an<Dictionary> dictionary;
    std::string language;
    std::unique_ptr<compat::DictionaryCodec> codec;
};

using DictionaryHandle = std::shared_ptr<DictionaryState>;

DictionaryHandle MakeState(an<Dictionary> dictionary, std::string language) {
    auto state = std::make_shared<DictionaryState>();
    state->dictionary = std::move(dictionary);
    state->language = std::move(language);
    return state;
}

DictionaryHandle Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<DictionaryHandle>(
        ctx, this_value, Bindings(ctx).dictionary, "dictionary");
}

const compat::DictionaryCodec& CodecFor(const DictionaryHandle& state) {
    if (!state->codec) {
        state->codec =
            std::make_unique<compat::DictionaryCodec>(state->dictionary);
    }
    return *state->codec;
}

Value StringsToValue(JSContext* ctx, const std::vector<std::string>& strings) {
    Value result = NewArray(ctx);
    uint32_t index = 0;
    for (const std::string& text : strings) {
        SetElement(ctx, result.get(), index++, NewString(ctx, text).get());
    }
    return result;
}

Value EntryToValue(JSContext* ctx,
                   const an<Dictionary>& dictionary,
                   const an<DictEntry>& entry) {
    Value object = NewObject(ctx);
    SetProperty(ctx, object.get(), "text", NewString(ctx, entry->text).get());
    SetProperty(ctx, object.get(), "comment",
                NewString(ctx, entry->comment).get());
    SetProperty(ctx, object.get(), "preedit",
                NewString(ctx, entry->preedit).get());
    SetProperty(ctx, object.get(), "weight",
                NewNumber(ctx, entry->weight).get());
    SetProperty(ctx, object.get(), "spellings",
                StringsToValue(
                    ctx, compat::DecodeDictionaryCode(dictionary, entry->code))
                    .get());
    SetProperty(ctx, object.get(), "commitCount",
                NewNumber(ctx, static_cast<double>(entry->commit_count)).get());
    return object;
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

        const DictionaryHandle state = Self(ctx, self);
        DictEntryIterator iterator;
        state->dictionary->LookupWords(&iterator, ToString(ctx, argv[0]),
                                       predictive, limit);
        Value result = NewArray(ctx);
        uint32_t index = 0;
        while (iterator.Peek()) {
            Value object =
                EntryToValue(ctx, state->dictionary, iterator.Peek());
            SetElement(ctx, result.get(), index++, object.get());
            iterator.Next();
        }
        return result.release();
    });
}

JSValue Decode(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        const JSClassID candidate_view = Bindings(ctx).candidate_view;
        if (argc < 1 || !IsCandidateView(argv[0], candidate_view)) {
            return JS_ThrowTypeError(ctx, "decode requires a candidate view");
        }
        const DictionaryHandle state = Self(ctx, self);
        const an<Candidate> candidate =
            CandidateFromView(argv[0], candidate_view);
        const auto spellings =
            compat::DecodeCandidateSpellings(state->dictionary, candidate);
        if (!spellings) {
            return JS_NULL;
        }
        return StringsToValue(ctx, *spellings).release();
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
        const DictionaryHandle state = Self(ctx, self);
        return MakeLearnableCandidate(ctx, Bindings(ctx).learnable_candidate,
                                      state->language, argv[0], CodecFor(state),
                                      false)
            .release();
    });
}

}  // namespace

void RegisterDictionary(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"lookup", LookupWords, 2},
        {"decode", Decode, 1},
        {"candidate", Candidate, 1},
    };
    DefineClass(ctx, "Dictionary", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]),
                DestroyHandle<DictionaryHandle>);
}

JSValue MakeDictionary(JSContext* ctx,
                       const Classes& classes,
                       const std::string& name) {
    try {
        return WrapHandle(ctx, classes.dictionary,
                          MakeState(compat::OpenDictionary(name),
                                    compat::LanguageComponent(name)),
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
        return WrapHandle(
                   ctx, classes.dictionary,
                   MakeState(compat::OpenDictionary(engine, name_space),
                             compat::ResolveMemoryLanguage(engine, name_space)),
                   Runtime::From(ctx)->calls().FrameLease(), "dictionary")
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
