#include "bindings/candidate_view.h"

#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <utility>

#include <rime/candidate.h>

#include "bindings/candidate_spec.h"
#include "bindings/offsets.h"
#include "bindings/rime_module.h"
#include "bindings/syllables.h"
#include "compat/candidate.h"
#include "compat/spans.h"
#include "lib/js/atoms.h"
#include "lib/js/class.h"

namespace rime {
namespace js {
namespace {

struct View {
    an<Candidate> candidate;
    LeaseRef lease;
    // The composition input the candidate's byte offsets refer to.
    std::string input;
    // The span in the native query that produced this candidate, preserved
    // across derivations such as with() and genuine.
    std::optional<QueryRange> query_range;
    // Phrase metadata is snapshotted while the translator that owns the
    // Language is alive. Reading language()->name() later would dangle.
    std::optional<compat::CandidatePhraseInfo> phrase;
    std::optional<compat::CandidatePhraseInfo> genuine_phrase;
};

std::optional<QueryRange> QueryRangeFromBytes(const std::string& input,
                                              size_t begin_byte,
                                              size_t end_byte) {
    if (end_byte < begin_byte || end_byte > input.size()) {
        return std::nullopt;
    }
    const size_t begin = Utf8ToJsIndex(input, begin_byte);
    const size_t end = Utf8ToJsIndex(input, end_byte);
    if (JsToUtf8Index(input, begin) != begin_byte ||
        JsToUtf8Index(input, end) != end_byte) {
        return std::nullopt;
    }
    return QueryRange{begin, end};
}

// ShadowCandidate takes text and comment but leaves preedit to the item, and a
// script may rewrite the preedit without changing what the candidate is. The
// type comes from the caller, because a filter may relabel a candidate the way
// rime's own simplifier does; the type it came from stays readable as `source`.
// start and end place the shadow in the composition, while the item remains the
// genuine candidate used for learning and deletion.
struct DerivedFields {
    std::string type;
    std::string text;
    std::string comment;
    std::string preedit;
    double quality = 0.0;
    size_t start = 0;
    size_t end = 0;
};

class DerivedCandidate : public ShadowCandidate {
public:
    DerivedCandidate(const an<Candidate>& item, DerivedFields fields)
        : ShadowCandidate(item,
                          fields.type,
                          fields.text,
                          fields.comment,
                          false),
          preedit_(std::move(fields.preedit)) {
        set_quality(fields.quality);
        set_start(fields.start);
        set_end(fields.end);
    }

    std::string preedit() const override { return preedit_; }

private:
    std::string preedit_;
};

void DestroyView(JSRuntime* runtime, JSValue object) {
    delete static_cast<View*>(
        JS_GetOpaque(object, Bindings(runtime).candidate_view));
}

View* Live(JSContext* ctx, JSValueConst this_value) {
    auto* view = static_cast<View*>(
        ThisPointer(ctx, this_value, Bindings(ctx).candidate_view));
    if (!view->lease.alive()) {
        throw Exception(
            "candidate is no longer live; use a candidate from this call", "");
    }
    return view;
}

Value MakeView(JSContext* ctx,
               JSClassID class_id,
               const an<Candidate>& candidate,
               LeaseRef lease,
               const std::string& input,
               std::optional<QueryRange> query_range,
               std::optional<compat::CandidatePhraseInfo> phrase,
               std::optional<compat::CandidatePhraseInfo> genuine_phrase) {
    auto* view = new View{candidate,
                          std::move(lease),
                          input,
                          std::move(query_range),
                          std::move(phrase),
                          std::move(genuine_phrase)};
    JSValue object = WrapNative(ctx, class_id, view);
    if (JS_IsException(object)) {
        delete view;
        return Value(ctx, object);
    }
    Value result(ctx, object);
    // No own properties can be added: identity lives in the object.
    Freeze(ctx, result.get());
    return result;
}

JSValue Text(JSContext* ctx,
             JSValueConst this_value,
             int /*argc*/,
             JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        return NewString(ctx, Live(ctx, this_value)->candidate->text())
            .release();
    });
}

JSValue Comment(JSContext* ctx,
                JSValueConst this_value,
                int /*argc*/,
                JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        return NewString(ctx, Live(ctx, this_value)->candidate->comment())
            .release();
    });
}

JSValue Preedit(JSContext* ctx,
                JSValueConst this_value,
                int /*argc*/,
                JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        return NewString(ctx, Live(ctx, this_value)->candidate->preedit())
            .release();
    });
}

// The type the candidate was produced with, before a filter changed it. rime
// asks the same question of its own gears: speller and single_char_filter both
// unwrap a shadow to find the type a candidate came from.
JSValue Source(JSContext* ctx,
               JSValueConst this_value,
               int /*argc*/,
               JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const an<Candidate> genuine =
            Candidate::GetGenuineCandidate(Live(ctx, this_value)->candidate);
        return NewString(ctx, genuine->type()).release();
    });
}

// The candidate rime would learn into: the one under any shadow a filter added.
JSValue Genuine(JSContext* ctx,
                JSValueConst this_value,
                int /*argc*/,
                JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = Live(ctx, this_value);
        return MakeView(ctx, Bindings(ctx).candidate_view,
                        Candidate::GetGenuineCandidate(view->candidate),
                        view->lease, view->input, view->query_range,
                        view->genuine_phrase, view->genuine_phrase)
            .release();
    });
}

// The concrete rime candidate class, in rime's dynamic-type order. Unlike
// `type`, it is not a behaviour label and cannot be changed by with().
JSValue Kind(JSContext* ctx,
             JSValueConst this_value,
             int /*argc*/,
             JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const char* name = "other";
        switch (compat::ClassifyCandidate(Live(ctx, this_value)->candidate)) {
            case compat::CandidateKind::kSentence:
                name = "sentence";
                break;
            case compat::CandidateKind::kPhrase:
                name = "phrase";
                break;
            case compat::CandidateKind::kSimple:
                name = "simple";
                break;
            case compat::CandidateKind::kShadow:
                name = "shadow";
                break;
            case compat::CandidateKind::kUniquified:
                name = "uniquified";
                break;
            case compat::CandidateKind::kOther:
                break;
        }
        return NewString(ctx, name).release();
    });
}

// Read-only Phrase metadata, or null when this view is not a native Phrase.
JSValue Phrase(JSContext* ctx,
               JSValueConst this_value,
               int /*argc*/,
               JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const std::optional<compat::CandidatePhraseInfo>& info =
            Live(ctx, this_value)->phrase;
        if (!info) {
            return JS_NULL;
        }
        const Atoms& atoms = AtomsOf(ctx);
        Value object = NewObject(ctx);
        Value language = info->has_language ? NewString(ctx, info->language)
                                            : Value(ctx, JS_NULL);
        SetProperty(ctx, object.get(), atoms.language, language.get());
        SetProperty(ctx, object.get(), atoms.weight,
                    NewNumber(ctx, info->weight).get());
        SetProperty(
            ctx, object.get(), atoms.commit_count,
            NewNumber(ctx, static_cast<double>(info->commit_count)).get());
        Freeze(ctx, object.get());
        return object.release();
    });
}

JSValue Type(JSContext* ctx,
             JSValueConst this_value,
             int /*argc*/,
             JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        return NewString(ctx, Live(ctx, this_value)->candidate->type())
            .release();
    });
}

JSValue Quality(JSContext* ctx,
                JSValueConst this_value,
                int /*argc*/,
                JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        return NewNumber(ctx, Live(ctx, this_value)->candidate->quality())
            .release();
    });
}

JSValue Start(JSContext* ctx,
              JSValueConst this_value,
              int /*argc*/,
              JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = Live(ctx, this_value);
        return NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                                  view->input, view->candidate->start())))
            .release();
    });
}

JSValue End(JSContext* ctx,
            JSValueConst this_value,
            int /*argc*/,
            JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = Live(ctx, this_value);
        return NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                                  view->input, view->candidate->end())))
            .release();
    });
}

// The span in the native query that produced this candidate, or null when the
// view did not come from a native query or its range does not fit the query.
JSValue ReadQueryRange(JSContext* ctx,
                       JSValueConst this_value,
                       int /*argc*/,
                       JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = Live(ctx, this_value);
        if (!view->query_range) {
            return JS_NULL;
        }
        const Atoms& atoms = AtomsOf(ctx);
        Value range = NewObject(ctx);
        SetProperty(
            ctx, range.get(), atoms.start,
            NewNumber(ctx, static_cast<double>(view->query_range->start))
                .get());
        SetProperty(
            ctx, range.get(), atoms.end,
            NewNumber(ctx, static_cast<double>(view->query_range->end)).get());
        Freeze(ctx, range.get());
        return range.release();
    });
}

// The syllable boundaries rime computed for this candidate. A null result
// means rime does not know: the candidate is a Phrase without a syllabifier.
// A candidate that is not a Phrase has one span, its own range.
JSValue Syllables(JSContext* ctx,
                  JSValueConst this_value,
                  int /*argc*/,
                  JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = Live(ctx, this_value);
        const std::vector<size_t> vertices =
            compat::CandidateVertices(view->candidate);
        if (vertices.size() < 2) {
            return JS_NULL;
        }
        return SyllablesToValue(ctx, vertices, view->input).release();
    });
}

JSValue ToJSON(JSContext* ctx,
               JSValueConst this_value,
               int /*argc*/,
               JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = Live(ctx, this_value);
        return CandidateToValue(ctx, view->candidate, view->input).release();
    });
}

// Reads an overridable field. Absent or undefined leaves the value alone.
void ReadQualityOverride(JSContext* ctx, JSValueConst object, double* value) {
    Value property = GetProperty(ctx, object, AtomsOf(ctx).quality);
    if (JS_IsUndefined(property.get())) {
        return;
    }
    *value = ToDouble(ctx, property.get());
}

void ReadOverride(JSContext* ctx,
                  JSValueConst object,
                  const char* name,
                  std::string* value) {
    Value property = GetProperty(ctx, object, name);
    if (JS_IsUndefined(property.get())) {
        return;
    }
    if (!JS_IsString(property.get())) {
        throw Exception(std::string(name) + " must be a string", "");
    }
    *value = ToString(ctx, property.get());
}

struct Range {
    size_t start = 0;
    size_t end = 0;
};

bool IsOverridableField(const char* name) {
    return std::strcmp(name, "text") == 0 ||
           std::strcmp(name, "comment") == 0 ||
           std::strcmp(name, "type") == 0 ||
           std::strcmp(name, "preedit") == 0 ||
           std::strcmp(name, "quality") == 0 ||
           std::strcmp(name, "start") == 0 || std::strcmp(name, "end") == 0;
}

std::optional<size_t> ReadIndexOverride(JSContext* ctx,
                                        JSValueConst object,
                                        const char* name,
                                        size_t input_length) {
    Value property = GetProperty(ctx, object, name);
    if (JS_IsUndefined(property.get())) {
        return std::nullopt;
    }
    if (!JS_IsNumber(property.get())) {
        throw Exception(std::string(name) + " must be a number", "");
    }
    const double number = ToDouble(ctx, property.get());
    if (!std::isfinite(number) || std::floor(number) != number || number < 0 ||
        number > static_cast<double>(input_length)) {
        throw Exception(
            std::string(name) + " must be an integer within the input", "");
    }
    return static_cast<size_t>(number);
}

Range ReadRange(JSContext* ctx,
                JSValueConst object,
                const an<Candidate>& candidate,
                const std::string& input) {
    const size_t input_length = JsLength(input);
    const std::optional<size_t> start_override =
        ReadIndexOverride(ctx, object, "start", input_length);
    const std::optional<size_t> end_override =
        ReadIndexOverride(ctx, object, "end", input_length);
    RequireJsBoundary(input, start_override, "start");
    RequireJsBoundary(input, end_override, "end");
    if (!start_override && !end_override) {
        return {candidate->start(), candidate->end()};
    }
    const size_t js_start =
        start_override.value_or(Utf8ToJsIndex(input, candidate->start()));
    const size_t js_end =
        end_override.value_or(Utf8ToJsIndex(input, candidate->end()));
    if (js_end < js_start) {
        throw Exception("candidate end must not come before its start", "");
    }
    return {
        start_override ? JsToUtf8Index(input, js_start) : candidate->start(),
        end_override ? JsToUtf8Index(input, js_end) : candidate->end()};
}

DerivedFields ReadDerivedFields(JSContext* ctx,
                                JSValueConst object,
                                const an<Candidate>& candidate,
                                const std::string& input) {
    DerivedFields fields;
    fields.type = candidate->type();
    fields.text = candidate->text();
    fields.comment = candidate->comment();
    fields.preedit = candidate->preedit();
    fields.quality = candidate->quality();
    ReadOverride(ctx, object, "text", &fields.text);
    ReadOverride(ctx, object, "comment", &fields.comment);
    ReadOverride(ctx, object, "type", &fields.type);
    ReadOverride(ctx, object, "preedit", &fields.preedit);
    ReadQualityOverride(ctx, object, &fields.quality);
    const Range range = ReadRange(ctx, object, candidate, input);
    fields.start = range.start;
    fields.end = range.end;
    return fields;
}

JSValue With(JSContext* ctx,
             JSValueConst this_value,
             int argc,
             JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        View* view = Live(ctx, this_value);
        JSValueConst overrides = argc > 0 ? argv[0] : JS_UNDEFINED;
        if (!JS_IsObject(overrides)) {
            return JS_ThrowTypeError(
                ctx, "candidate.with() takes an object of fields to change");
        }

        JSPropertyEnum* names = nullptr;
        uint32_t count = 0;
        if (JS_GetOwnPropertyNames(ctx, &names, &count, overrides,
                                   JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
            return JS_EXCEPTION;
        }
        std::string rejected;
        for (uint32_t i = 0; i < count && rejected.empty(); ++i) {
            const char* name = JS_AtomToCString(ctx, names[i].atom);
            if (!name) {
                JS_FreePropertyEnum(ctx, names, count);
                return JS_EXCEPTION;
            }
            if (!IsOverridableField(name)) {
                rejected = name;
            }
            JS_FreeCString(ctx, name);
        }
        JS_FreePropertyEnum(ctx, names, count);
        if (!rejected.empty()) {
            return JS_ThrowTypeError(ctx,
                                     "candidate.with() cannot change '%s'; "
                                     "only text, comment, type, preedit, "
                                     "quality, start and end are overridable",
                                     rejected.c_str());
        }

        DerivedFields fields =
            ReadDerivedFields(ctx, overrides, view->candidate, view->input);
        auto derived =
            New<DerivedCandidate>(view->candidate, std::move(fields));
        return MakeView(ctx, Bindings(ctx).candidate_view, derived, view->lease,
                        view->input, view->query_range, std::nullopt,
                        view->genuine_phrase)
            .release();
    });
}

}  // namespace

void RegisterCandidateView(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"with", With, 1},
        {"toJSON", ToJSON, 0},
    };
    DefineClass(ctx, "CandidateView", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyView);

    static const Getter kGetters[] = {
        {"text", Text},
        {"comment", Comment},
        {"preedit", Preedit},
        {"quality", Quality},
        {"kind", Kind},
        {"type", Type},
        {"phrase", Phrase},
        {"source", Source},
        {"genuine", Genuine},
        {"start", Start},
        {"end", End},
        {"queryRange", ReadQueryRange},
        {"syllables", Syllables},
    };
    DefineGetters(ctx, *class_id, kGetters,
                  sizeof(kGetters) / sizeof(kGetters[0]));
}

std::optional<QueryRange> QueryRangeFor(const an<Candidate>& candidate,
                                        const QueryOrigin& origin) {
    if (!candidate || candidate->start() < origin.segment_start ||
        candidate->end() < origin.segment_start) {
        return std::nullopt;
    }
    return QueryRangeFromBytes(origin.input,
                               candidate->start() - origin.segment_start,
                               candidate->end() - origin.segment_start);
}

Value CandidateToView(JSContext* ctx,
                      JSClassID class_id,
                      const an<Candidate>& candidate,
                      LeaseRef lease,
                      const std::string& input,
                      std::optional<QueryRange> query_range) {
    const an<Candidate> genuine = Candidate::GetGenuineCandidate(candidate);
    std::optional<compat::CandidatePhraseInfo> phrase =
        compat::CandidatePhrase(candidate);
    std::optional<compat::CandidatePhraseInfo> genuine_phrase =
        genuine.get() == candidate.get() ? phrase
                                         : compat::CandidatePhrase(genuine);
    return MakeView(ctx, class_id, candidate, std::move(lease), input,
                    std::move(query_range), std::move(phrase),
                    std::move(genuine_phrase));
}

an<Candidate> CandidateFromView(JSValueConst value, JSClassID class_id) {
    auto* view = static_cast<View*>(JS_GetOpaque(value, class_id));
    if (!view) {
        return nullptr;
    }
    if (!view->lease.alive()) {
        throw Exception(
            "candidate is no longer live; use a candidate from this call", "");
    }
    return view->candidate;
}

bool IsCandidateView(JSValueConst value, JSClassID class_id) {
    return JS_GetOpaque(value, class_id) != nullptr;
}

}  // namespace js
}  // namespace rime
