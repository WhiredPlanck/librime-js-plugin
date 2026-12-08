#include "gear/js_segmentor.h"

#include <rime/common.h>

#include "bindings/input_spec.h"
#include "host.h"

namespace rime {
namespace js {
namespace {

size_t ReadSize(JSContext* ctx,
                JSValueConst object,
                const char* name,
                size_t fallback) {
    Value value = GetProperty(ctx, object, name);
    if (JS_IsUndefined(value.get()) || JS_IsNull(value.get())) {
        return fallback;
    }
    const int32_t number = ToInt32(ctx, value.get());
    return number < 0 ? fallback : static_cast<size_t>(number);
}

void ReadTags(JSContext* ctx, JSValueConst spec, Segment* segment) {
    Value tags = GetProperty(ctx, spec, "tags");
    if (!JS_IsArray(tags.get())) {
        return;
    }
    const int32_t count =
        ToInt32(ctx, GetProperty(ctx, tags.get(), "length").get());
    for (int32_t index = 0; index < count; ++index) {
        segment->tags.insert(ToString(
            ctx,
            GetElement(ctx, tags.get(), static_cast<uint32_t>(index)).get()));
    }
}

// Adds the segments a script described. Rime only accepts a segment that starts
// where the current one does, so anything after that point is dropped first,
// the same way the built-in matcher does it. Confirmed segments are never
// dropped: a script cannot re-segment text the user has already chosen.
void ApplySegments(JSContext* ctx,
                   Segmentation* segmentation,
                   JSValueConst descriptions) {
    if (!JS_IsArray(descriptions)) {
        throw Exception("segment(): segments must be an array", "");
    }
    const size_t confirmed = segmentation->GetConfirmedPosition();
    const int32_t count =
        ToInt32(ctx, GetProperty(ctx, descriptions, "length").get());
    for (int32_t index = 0; index < count; ++index) {
        Value spec =
            GetElement(ctx, descriptions, static_cast<uint32_t>(index));
        if (!JS_IsObject(spec.get())) {
            throw Exception("segment(): each segment must be an object", "");
        }
        const size_t start = ReadSize(ctx, spec.get(), "start",
                                      segmentation->GetCurrentStartPosition());
        const size_t end = ReadSize(ctx, spec.get(), "end", start);
        if (end < start) {
            throw Exception("segment(): end must not come before start", "");
        }
        Segment segment(start, end);
        ReadTags(ctx, spec.get(), &segment);

        while (segmentation->GetCurrentStartPosition() > start &&
               segmentation->GetCurrentStartPosition() > confirmed) {
            segmentation->pop_back();
        }
        segmentation->AddSegment(segment);
    }
}

}  // namespace

JsSegmentor::JsSegmentor(const Ticket& ticket, an<Host> host)
    : Segmentor(ticket), GearBase(ticket, std::move(host)) {}

bool JsSegmentor::Proceed(Segmentation* segmentation) {
    if (!ready()) {
        return true;
    }
    Runtime::Access access(runtime());
    JSContext* ctx = access.context();
    try {
        const SegmentAnchor anchor{
            segmentation, segmentation->empty() ? 0 : segmentation->size() - 1,
            nullptr};
        Frame frame(*this, EntryKind::segmentor, anchor);
        Value info = SegmentationToValue(ctx, host_->classes(), *segmentation,
                                         runtime()->calls().FrameLease());
        JSValueConst argv[] = {info.get()};
        Value result = CallHandler("segment", 1, argv);
        if (result.empty() || JS_IsUndefined(result.get())) {
            return true;
        }
        if (JS_IsBool(result.get())) {
            return ToBool(ctx, result.get());
        }
        if (!JS_IsObject(result.get())) {
            throw Exception(
                "segment() must return undefined, a boolean or an object", "");
        }
        Value segments = GetProperty(ctx, result.get(), "segments");
        if (!JS_IsUndefined(segments.get())) {
            ApplySegments(ctx, segmentation, segments.get());
        }
        Value stop = GetProperty(ctx, result.get(), "stop");
        return JS_IsUndefined(stop.get()) || !ToBool(ctx, stop.get());
    } catch (const std::exception& error) {
        LOG(ERROR) << "js: segmentor '" << identity()
                   << "' failed: " << error.what() << ErrorStack(error);
        return true;
    }
}

}  // namespace js
}  // namespace rime
