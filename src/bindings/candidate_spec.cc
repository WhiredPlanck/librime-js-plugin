#include "bindings/candidate_spec.h"

#include "bindings/candidate_view.h"
#include "bindings/learnable_candidate.h"
#include "bindings/offsets.h"
#include "bindings/rime_module.h"

namespace rime {
namespace js {

namespace {

std::string OptionalString(JSContext* ctx,
                           JSValueConst object,
                           const char* name) {
    Value value = GetProperty(ctx, object, name);
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return {};
    }
    return ToString(ctx, value.get());
}

double OptionalNumber(JSContext* ctx,
                      JSValueConst object,
                      const char* name,
                      double fallback) {
    Value value = GetProperty(ctx, object, name);
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return fallback;
    }
    return ToDouble(ctx, value.get());
}

}  // namespace

Value CandidateToValue(JSContext* ctx,
                       const an<Candidate>& candidate,
                       const std::string& input) {
    Value object = NewObject(ctx);
    SetProperty(ctx, object.get(), "text",
                NewString(ctx, candidate->text()).get());
    SetProperty(ctx, object.get(), "comment",
                NewString(ctx, candidate->comment()).get());
    SetProperty(ctx, object.get(), "preedit",
                NewString(ctx, candidate->preedit()).get());
    SetProperty(ctx, object.get(), "quality",
                NewNumber(ctx, candidate->quality()).get());
    SetProperty(ctx, object.get(), "type",
                NewString(ctx, candidate->type()).get());
    SetProperty(ctx, object.get(), "start",
                NewNumber(ctx, static_cast<double>(
                                   Utf8ToJsIndex(input, candidate->start())))
                    .get());
    SetProperty(ctx, object.get(), "end",
                NewNumber(ctx, static_cast<double>(
                                   Utf8ToJsIndex(input, candidate->end())))
                    .get());
    return object;
}

an<Candidate> CandidateFromValue(JSContext* ctx,
                                 JSValueConst value,
                                 const CandidateDefaults& defaults,
                                 JSClassID view_class,
                                 const std::string& input) {
    if (view_class != 0 && IsCandidateView(value, view_class)) {
        return CandidateFromView(value, view_class);
    }
    const Classes& classes = Bindings(ctx);
    if (IsLearnableCandidate(value, classes.learnable_candidate)) {
        return LearnableCandidateFromValue(
            ctx, value, classes.learnable_candidate, defaults, input);
    }
    if (JS_IsString(value)) {
        return New<SimpleCandidate>(defaults.type, defaults.start, defaults.end,
                                    ToString(ctx, value));
    }
    if (!JS_IsObject(value)) {
        throw Exception("candidate must be a string or an object", "");
    }

    Value text = GetProperty(ctx, value, "text");
    if (!JS_IsString(text.get())) {
        throw Exception(
            "candidate has no text; a spread view loses its fields, use "
            "candidate.with({ ... })",
            "");
    }
    const std::string type = OptionalString(ctx, value, "type");
    const Value start = GetProperty(ctx, value, "start");
    const Value end = GetProperty(ctx, value, "end");
    size_t byte_start = defaults.start;
    size_t byte_end = defaults.end;
    if (!JS_IsUndefined(start.get()) || !JS_IsUndefined(end.get())) {
        const auto index = [ctx](JSValueConst value) {
            const int32_t number = ToInt32(ctx, value);
            return number < 0 ? size_t{0} : static_cast<size_t>(number);
        };
        const size_t js_start = JS_IsUndefined(start.get())
                                    ? Utf8ToJsIndex(input, defaults.start)
                                    : index(start.get());
        const size_t js_end = JS_IsUndefined(end.get())
                                  ? Utf8ToJsIndex(input, defaults.end)
                                  : index(end.get());
        if (js_end < js_start) {
            throw Exception("candidate end must not come before its start", "");
        }
        byte_start = JsToUtf8Index(input, js_start);
        byte_end = JsToUtf8Index(input, js_end);
    }
    auto candidate = New<SimpleCandidate>(
        type.empty() ? defaults.type : type, byte_start, byte_end,
        ToString(ctx, text.get()), OptionalString(ctx, value, "comment"),
        OptionalString(ctx, value, "preedit"));
    candidate->set_quality(OptionalNumber(ctx, value, "quality", 0.0));
    return candidate;
}

}  // namespace js
}  // namespace rime
