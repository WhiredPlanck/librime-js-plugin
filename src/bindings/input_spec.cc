#include "bindings/input_spec.h"

#include "bindings/rime_module.h"
#include "bindings/segment_view.h"

namespace rime {
namespace js {

Value SegmentationToValue(JSContext* ctx,
                          const Classes& classes,
                          Segmentation& segmentation,
                          LeaseRef lease) {
    Value object = NewObject(ctx);
    SetProperty(ctx, object.get(), "input",
                NewString(ctx, segmentation.input()).get());

    Value segments = NewArray(ctx);
    for (size_t index = 0; index < segmentation.size(); ++index) {
        const SegmentAnchor anchor{&segmentation, index, nullptr};
        SetElement(
            ctx, segments.get(), static_cast<uint32_t>(index),
            SegmentToView(ctx, classes.segment_view, anchor, lease).get());
    }
    SetProperty(ctx, object.get(), "segments", segments.get());

    if (!segmentation.empty()) {
        const SegmentAnchor anchor{&segmentation, segmentation.size() - 1,
                                   nullptr};
        Value segment = SegmentToView(ctx, classes.segment_view, anchor, lease);
        SetProperty(ctx, object.get(), "segment", segment.get());
    }

    SetProperty(ctx, object.get(), "currentStart",
                NewNumber(ctx, static_cast<double>(
                                   segmentation.GetCurrentStartPosition()))
                    .get());
    SetProperty(ctx, object.get(), "currentEnd",
                NewNumber(ctx, static_cast<double>(
                                   segmentation.GetCurrentEndPosition()))
                    .get());
    return object;
}

Value KeyEventToValue(JSContext* ctx, const KeyEvent& key_event) {
    Value object = NewObject(ctx);
    SetProperty(ctx, object.get(), "repr",
                NewString(ctx, key_event.repr()).get());
    SetProperty(ctx, object.get(), "keycode",
                NewNumber(ctx, static_cast<double>(key_event.keycode())).get());
    SetProperty(
        ctx, object.get(), "modifier",
        NewNumber(ctx, static_cast<double>(key_event.modifier())).get());
    SetProperty(ctx, object.get(), "shift",
                NewBool(ctx, key_event.shift()).get());
    SetProperty(ctx, object.get(), "ctrl",
                NewBool(ctx, key_event.ctrl()).get());
    SetProperty(ctx, object.get(), "alt", NewBool(ctx, key_event.alt()).get());
    SetProperty(ctx, object.get(), "caps",
                NewBool(ctx, key_event.caps()).get());
    SetProperty(ctx, object.get(), "super",
                NewBool(ctx, key_event.super()).get());
    SetProperty(ctx, object.get(), "release",
                NewBool(ctx, key_event.release()).get());
    return object;
}

}  // namespace js
}  // namespace rime
