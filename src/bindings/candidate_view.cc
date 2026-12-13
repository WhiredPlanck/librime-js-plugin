#include "bindings/candidate_view.h"

#include <cstring>
#include <string>

#include <rime/candidate.h>

#include "bindings/candidate_spec.h"
#include "bindings/offsets.h"
#include "bindings/rime_module.h"
#include "bindings/syllables.h"
#include "compat/spans.h"
#include "lib/js/class.h"

namespace rime {
namespace js {
namespace {

struct View {
    an<Candidate> candidate;
    LeaseRef lease;
    // The composition input the candidate's byte offsets refer to.
    std::string input;
};

// ShadowCandidate takes text and comment but leaves preedit to the item, and a
// script may rewrite the preedit without changing what the candidate is. The
// type comes from the caller, because a filter may relabel a candidate the way
// rime's own simplifier does; the type it came from stays readable as `source`.
class DerivedCandidate : public ShadowCandidate {
public:
    DerivedCandidate(const an<Candidate>& item,
                     const std::string& type,
                     const std::string& text,
                     const std::string& comment,
                     const std::string& preedit,
                     double quality)
        : ShadowCandidate(item, type, text, comment, false), preedit_(preedit) {
        set_quality(quality);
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
        return CandidateToView(ctx, Bindings(ctx).candidate_view,
                               Candidate::GetGenuineCandidate(view->candidate),
                               view->lease, view->input)
            .release();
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
    Value property = GetProperty(ctx, object, "quality");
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
            if (std::strcmp(name, "text") != 0 &&
                std::strcmp(name, "comment") != 0 &&
                std::strcmp(name, "type") != 0 &&
                std::strcmp(name, "preedit") != 0 &&
                std::strcmp(name, "quality") != 0) {
                rejected = name;
            }
            JS_FreeCString(ctx, name);
        }
        JS_FreePropertyEnum(ctx, names, count);
        if (!rejected.empty()) {
            return JS_ThrowTypeError(ctx,
                                     "candidate.with() cannot change '%s'; "
                                     "only text, comment, type, "
                                     "preedit and quality are overridable",
                                     rejected.c_str());
        }

        std::string text = view->candidate->text();
        std::string comment = view->candidate->comment();
        std::string type = view->candidate->type();
        std::string preedit = view->candidate->preedit();
        double quality = view->candidate->quality();
        ReadOverride(ctx, overrides, "text", &text);
        ReadOverride(ctx, overrides, "comment", &comment);
        ReadOverride(ctx, overrides, "type", &type);
        ReadOverride(ctx, overrides, "preedit", &preedit);
        ReadQualityOverride(ctx, overrides, &quality);

        auto derived = New<DerivedCandidate>(view->candidate, type, text,
                                             comment, preedit, quality);
        return CandidateToView(ctx, Bindings(ctx).candidate_view, derived,
                               view->lease, view->input)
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
        {"text", Text},           {"comment", Comment}, {"preedit", Preedit},
        {"quality", Quality},     {"type", Type},       {"source", Source},
        {"genuine", Genuine},     {"start", Start},     {"end", End},
        {"syllables", Syllables},
    };
    DefineGetters(ctx, *class_id, kGetters,
                  sizeof(kGetters) / sizeof(kGetters[0]));
}

Value CandidateToView(JSContext* ctx,
                      JSClassID class_id,
                      const an<Candidate>& candidate,
                      LeaseRef lease,
                      const std::string& input) {
    auto* view = new View{candidate, std::move(lease), input};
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
