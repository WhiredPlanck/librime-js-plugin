#include "bindings/candidate_spec.h"

#include "bindings/candidate_view.h"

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

size_t OptionalSize(JSContext* ctx,
                    JSValueConst object,
                    const char* name,
                    size_t fallback) {
    Value value = GetProperty(ctx, object, name);
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return fallback;
    }
    const int64_t number = ToInt32(ctx, value.get());
    return number < 0 ? fallback : static_cast<size_t>(number);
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

Value CandidateToValue(JSContext* ctx, const an<Candidate>& candidate) {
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
                NewNumber(ctx, static_cast<double>(candidate->start())).get());
    SetProperty(ctx, object.get(), "end",
                NewNumber(ctx, static_cast<double>(candidate->end())).get());
    return object;
}

an<Candidate> CandidateFromValue(JSContext* ctx,
                                 JSValueConst value,
                                 const CandidateDefaults& defaults,
                                 JSClassID view_class) {
    if (view_class != 0 && IsCandidateView(value, view_class)) {
        return CandidateFromView(value, view_class);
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
    auto candidate = New<SimpleCandidate>(
        type.empty() ? defaults.type : type,
        OptionalSize(ctx, value, "start", defaults.start),
        OptionalSize(ctx, value, "end", defaults.end),
        ToString(ctx, text.get()), OptionalString(ctx, value, "comment"),
        OptionalString(ctx, value, "preedit"));
    candidate->set_quality(OptionalNumber(ctx, value, "quality", 0.0));
    return candidate;
}

}  // namespace js
}  // namespace rime
