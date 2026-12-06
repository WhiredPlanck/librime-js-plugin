#include "bindings/input_spec.h"

namespace rime {
namespace js {
namespace {

const char* StatusName(Segment::Status status) {
    switch (status) {
        case Segment::kGuess:
            return "guess";
        case Segment::kSelected:
            return "selected";
        case Segment::kConfirmed:
            return "confirmed";
        case Segment::kVoid:
        default:
            return "void";
    }
}

}  // namespace

Value SegmentToValue(JSContext* ctx, const Segment& segment) {
    Value object = NewObject(ctx);
    SetProperty(ctx, object.get(), "start",
                NewNumber(ctx, static_cast<double>(segment.start)).get());
    SetProperty(ctx, object.get(), "end",
                NewNumber(ctx, static_cast<double>(segment.end)).get());
    SetProperty(ctx, object.get(), "length",
                NewNumber(ctx, static_cast<double>(segment.length)).get());
    SetProperty(ctx, object.get(), "status",
                NewString(ctx, StatusName(segment.status)).get());
    SetProperty(
        ctx, object.get(), "selectedIndex",
        NewNumber(ctx, static_cast<double>(segment.selected_index)).get());
    SetProperty(ctx, object.get(), "prompt",
                NewString(ctx, segment.prompt).get());

    Value tags = NewArray(ctx);
    uint32_t index = 0;
    for (const auto& tag : segment.tags) {
        SetElement(ctx, tags.get(), index++, NewString(ctx, tag).get());
    }
    SetProperty(ctx, object.get(), "tags", tags.get());
    return object;
}

Value SegmentationToValue(JSContext* ctx, const Segmentation& segmentation) {
    Value object = NewObject(ctx);
    SetProperty(ctx, object.get(), "input",
                NewString(ctx, segmentation.input()).get());

    Value segments = NewArray(ctx);
    uint32_t index = 0;
    for (const auto& segment : segmentation) {
        SetElement(ctx, segments.get(), index++,
                   SegmentToValue(ctx, segment).get());
    }
    SetProperty(ctx, object.get(), "segments", segments.get());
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
