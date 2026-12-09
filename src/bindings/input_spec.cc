#include "bindings/input_spec.h"

#include <rime/key_table.h>

#include "bindings/rime_module.h"
#include "bindings/offsets.h"
#include "bindings/segment_view.h"

namespace rime {
namespace js {

Value SegmentsToArray(JSContext* ctx,
                      const Classes& classes,
                      Segmentation& segmentation,
                      LeaseRef lease,
                      const std::string& input) {
    Value segments = NewArray(ctx);
    for (size_t index = 0; index < segmentation.size(); ++index) {
        const SegmentAnchor anchor{&segmentation, index, nullptr};
        SetElement(
            ctx, segments.get(), static_cast<uint32_t>(index),
            SegmentToView(ctx, classes.segment_view, anchor, lease, input)
                .get());
    }
    return segments;
}

Value SegmentationToValue(JSContext* ctx,
                          const Classes& classes,
                          Segmentation& segmentation,
                          LeaseRef lease,
                          const std::string& input) {
    Value object = NewObject(ctx);
    SetProperty(ctx, object.get(), "input",
                NewString(ctx, segmentation.input()).get());
    SetProperty(
        ctx, object.get(), "segments",
        SegmentsToArray(ctx, classes, segmentation, lease, input).get());

    if (!segmentation.empty()) {
        const SegmentAnchor anchor{&segmentation, segmentation.size() - 1,
                                   nullptr};
        Value segment =
            SegmentToView(ctx, classes.segment_view, anchor, lease, input);
        SetProperty(ctx, object.get(), "segment", segment.get());
    }

    SetProperty(
        ctx, object.get(), "currentStart",
        NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                           input, segmentation.GetCurrentStartPosition())))
            .get());
    SetProperty(
        ctx, object.get(), "currentEnd",
        NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                           input, segmentation.GetCurrentEndPosition())))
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

JSValue ParseKey(JSContext* ctx,
                 JSValueConst /*this_value*/,
                 int argc,
                 JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "parseKey requires a key name");
        }
        // rime owns the key-name table, so a script that has an "accept" string
        // from the schema asks here instead of keeping a copy of the names.
        const KeyEvent key(ToString(ctx, argv[0]));
        if (key.keycode() == 0 && key.modifier() == 0) {
            return JS_NULL;
        }
        return KeyEventToValue(ctx, key).release();
    });
}

JSValue ParseSequence(JSContext* ctx,
                      JSValueConst /*this_value*/,
                      int argc,
                      JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "parseSequence requires a sequence");
        }
        // Same parser rime uses for send_sequence, so braces, modifiers and
        // named keys all follow the schema's syntax without a copy here.
        KeySequence sequence;
        if (!sequence.Parse(ToString(ctx, argv[0]))) {
            return JS_NULL;
        }
        Value result = NewArray(ctx);
        uint32_t index = 0;
        for (const KeyEvent& key : sequence) {
            SetElement(ctx, result.get(), index++,
                       KeyEventToValue(ctx, key).get());
        }
        return result.release();
    });
}

}  // namespace js
}  // namespace rime
