#include "bindings/learnable_candidate.h"

#include <cctype>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <rime/dict/vocabulary.h>

#include "bindings/offsets.h"
#include "compat/candidate.h"
#include "compat/rime.h"
#include "lib/js/class.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

struct LearnableSpec {
    std::string language;
    std::string text;
    std::string custom_code;
    std::string comment;
    std::string preedit;
    std::string type;
    double quality = 0.0;
    double weight = 0.0;
    int commit_count = 0;
    std::optional<size_t> start;
    std::optional<size_t> end;
    Code code;
    std::vector<std::string> spellings;
};

struct Range {
    size_t start = 0;
    size_t end = 0;
};

std::string RequiredString(JSContext* ctx,
                           JSValueConst object,
                           const char* name,
                           const char* error) {
    const Value value = GetProperty(ctx, object, name);
    if (!JS_IsString(value.get())) {
        throw Exception(error, "");
    }
    return ToString(ctx, value.get());
}

std::string OptionalString(JSContext* ctx,
                           JSValueConst object,
                           const char* name) {
    const Value value = GetProperty(ctx, object, name);
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return {};
    }
    if (!JS_IsString(value.get())) {
        throw Exception(std::string(name) + " must be a string", "");
    }
    return ToString(ctx, value.get());
}

double OptionalNumber(JSContext* ctx,
                      JSValueConst object,
                      const char* name,
                      double fallback) {
    const Value value = GetProperty(ctx, object, name);
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return fallback;
    }
    if (!JS_IsNumber(value.get())) {
        throw Exception(std::string(name) + " must be a number", "");
    }
    return ToDouble(ctx, value.get());
}

int OptionalCommitCount(JSContext* ctx, JSValueConst object) {
    const Value value = GetProperty(ctx, object, "commitCount");
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return 0;
    }
    if (!JS_IsNumber(value.get())) {
        throw Exception("commitCount must be a number", "");
    }
    const double number = ToDouble(ctx, value.get());
    if (!std::isfinite(number) || std::floor(number) != number || number < 0 ||
        number > static_cast<double>((std::numeric_limits<int>::max)())) {
        throw Exception("commitCount must be a non-negative integer", "");
    }
    return static_cast<int>(number);
}

std::vector<std::string> OptionalSpellings(JSContext* ctx,
                                           JSValueConst object) {
    static constexpr const char* kInvalidSpelling =
        "spellings must be non-empty strings without whitespace";
    const Value value = GetProperty(ctx, object, "spellings");
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return {};
    }
    if (!JS_IsArray(value.get())) {
        throw Exception("spellings must be an array of strings", "");
    }
    int64_t length = 0;
    if (JS_GetLength(ctx, value.get(), &length) < 0) {
        ThrowPending(ctx);
    }
    if (length == 0) {
        throw Exception("spellings must not be empty", "");
    }
    if (length > std::numeric_limits<uint32_t>::max()) {
        throw Exception("spellings must be an array of strings", "");
    }
    std::vector<std::string> spellings;
    spellings.reserve(static_cast<size_t>(length));
    for (int64_t index = 0; index < length; ++index) {
        const Value item =
            GetElement(ctx, value.get(), static_cast<uint32_t>(index));
        if (!JS_IsString(item.get())) {
            throw Exception(kInvalidSpelling, "");
        }
        std::string spelling = ToString(ctx, item.get());
        if (spelling.empty()) {
            throw Exception(kInvalidSpelling, "");
        }
        for (unsigned char c : spelling) {
            if (std::isspace(c)) {
                throw Exception(kInvalidSpelling, "");
            }
        }
        spellings.push_back(std::move(spelling));
    }
    return spellings;
}

std::optional<size_t> OptionalIndex(JSContext* ctx,
                                    JSValueConst object,
                                    const char* name) {
    const Value value = GetProperty(ctx, object, name);
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return std::nullopt;
    }
    if (!JS_IsNumber(value.get())) {
        throw Exception(std::string(name) + " must be a number", "");
    }
    const double number = ToDouble(ctx, value.get());
    // SIZE_MAX rounds up to 2^64 as a double, so >= rejects that boundary.
    if (!std::isfinite(number) || std::floor(number) != number || number < 0 ||
        number >= static_cast<double>(std::numeric_limits<size_t>::max())) {
        throw Exception(
            std::string(name) + " must be an integer within the input", "");
    }
    return static_cast<size_t>(number);
}

void DestroyLearnableSpec(JSRuntime* /*runtime*/, JSValue value) {
    delete static_cast<LearnableSpec*>(
        JS_GetOpaque(value, JS_GetClassID(value)));
}

LearnableSpec* Live(JSContext* ctx, JSValueConst value, JSClassID class_id) {
    auto* spec =
        static_cast<LearnableSpec*>(JS_GetOpaque2(ctx, value, class_id));
    if (!spec) {
        ThrowPending(ctx);
    }
    return spec;
}

LearnableSpec ReadSpec(JSContext* ctx,
                       JSValueConst input,
                       const std::string& language,
                       bool require_custom_code) {
    if (!JS_IsObject(input)) {
        throw Exception("candidate() requires a spec object", "");
    }
    LearnableSpec spec;
    spec.language = language;
    spec.text = RequiredString(ctx, input, "text",
                               "candidate() requires a text string");
    if (require_custom_code) {
        spec.custom_code =
            RequiredString(ctx, input, "customCode",
                           "candidate() requires a customCode string");
        if (spec.custom_code.empty()) {
            throw Exception(
                "candidate() requires a non-empty customCode string", "");
        }
    } else {
        const Value custom = GetProperty(ctx, input, "customCode");
        if (!JS_IsUndefined(custom.get()) && !JS_IsNull(custom.get())) {
            if (!JS_IsString(custom.get())) {
                throw Exception("customCode must be a string", "");
            }
            spec.custom_code = ToString(ctx, custom.get());
        }
        spec.spellings = OptionalSpellings(ctx, input);
        if (spec.spellings.empty() && spec.custom_code.empty()) {
            throw Exception(
                "candidate() requires spellings or a customCode string", "");
        }
    }
    spec.comment = OptionalString(ctx, input, "comment");
    spec.preedit = OptionalString(ctx, input, "preedit");
    spec.type = OptionalString(ctx, input, "type");
    spec.quality = OptionalNumber(ctx, input, "quality", 0.0);
    spec.weight = OptionalNumber(ctx, input, "weight", 0.0);
    spec.commit_count = OptionalCommitCount(ctx, input);
    spec.start = OptionalIndex(ctx, input, "start");
    spec.end = OptionalIndex(ctx, input, "end");
    if (spec.start && spec.end && *spec.end < *spec.start) {
        throw Exception("candidate end must not come before its start", "");
    }
    return spec;
}

Range ResolveRange(const LearnableSpec& spec,
                   const CandidateDefaults& defaults,
                   const std::string& input) {
    if (!spec.start && !spec.end) {
        return {defaults.start, defaults.end};
    }
    const size_t input_length = JsLength(input);
    const auto checked = [input_length](const std::optional<size_t>& index,
                                        const char* name) {
        if (index && *index > input_length) {
            throw Exception(
                std::string(name) + " must be an integer within the input", "");
        }
    };
    checked(spec.start, "start");
    checked(spec.end, "end");
    RequireJsBoundary(input, spec.start, "start");
    RequireJsBoundary(input, spec.end, "end");
    const size_t js_start =
        spec.start ? *spec.start : Utf8ToJsIndex(input, defaults.start);
    const size_t js_end =
        spec.end ? *spec.end : Utf8ToJsIndex(input, defaults.end);
    if (js_end < js_start) {
        throw Exception("candidate end must not come before its start", "");
    }
    return {spec.start ? JsToUtf8Index(input, js_start) : defaults.start,
            spec.end ? JsToUtf8Index(input, js_end) : defaults.end};
}

}  // namespace

void RegisterLearnableCandidate(JSContext* ctx, JSClassID* class_id) {
    DefineClass(ctx, "LearnableCandidate", class_id, nullptr, 0,
                DestroyLearnableSpec);
}

Value MakeLearnableCandidate(JSContext* ctx,
                             JSClassID class_id,
                             const std::string& language,
                             JSValueConst input,
                             const compat::DictionaryCodec& codec,
                             bool require_custom_code) {
    auto spec = std::make_unique<LearnableSpec>(
        ReadSpec(ctx, input, language, require_custom_code));
    if (!spec->spellings.empty()) {
        std::string code_text;
        for (const std::string& spelling : spec->spellings) {
            if (!code_text.empty()) {
                code_text += ' ';
            }
            code_text += spelling;
        }
        spec->code = codec.Encode(code_text);
        if (spec->code.empty()) {
            throw Exception("spellings must name syllables in the dictionary",
                            "");
        }
    } else {
        // script_translator learns through the aggregated syllable code rather
        // than each element's custom_code; encoding the syllables lets that
        // native path store the same user entry table_translator stores.
        spec->code = codec.Encode(spec->custom_code);
    }
    JSValue object = WrapNative(ctx, class_id, spec.get());
    if (JS_IsException(object)) {
        return Value(ctx, object);
    }
    spec.release();
    Value result(ctx, object);
    Freeze(ctx, result.get());
    return result;
}

bool IsLearnableCandidate(JSValueConst value, JSClassID class_id) {
    return class_id != 0 && JS_GetOpaque(value, class_id) != nullptr;
}

an<Candidate> LearnableCandidateFromValue(JSContext* ctx,
                                          JSValueConst value,
                                          JSClassID class_id,
                                          const CandidateDefaults& defaults,
                                          const std::string& input) {
    const LearnableSpec* spec = Live(ctx, value, class_id);
    const Range range = ResolveRange(*spec, defaults, input);
    DictEntry entry;
    entry.text = spec->text;
    entry.preedit = spec->preedit;
    entry.comment = spec->comment;
    entry.custom_code = spec->custom_code;
    entry.code = spec->code;
    entry.weight = spec->weight;
    entry.commit_count = spec->commit_count;
    const std::string& type = spec->type.empty() ? defaults.type : spec->type;
    return compat::MakeLearnableCandidate(spec->language, type, range.start,
                                          range.end, spec->quality, entry);
}

}  // namespace js
}  // namespace rime
