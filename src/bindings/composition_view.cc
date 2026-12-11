#include "bindings/composition_view.h"

#include <utility>

#include "bindings/input_spec.h"
#include "bindings/offsets.h"
#include "bindings/rime_module.h"
#include "bindings/segment_view.h"
#include "lib/js/class.h"

namespace rime {
namespace js {
namespace {

struct View {
    Segmentation* segmentation;
    LeaseRef lease;
};

void DestroyView(JSRuntime* runtime, JSValue object) {
    delete static_cast<View*>(
        JS_GetOpaque(object, Bindings(runtime).composition_view));
}

Segmentation* Live(JSContext* ctx, JSValueConst this_value) {
    auto* view = static_cast<View*>(
        ThisPointer(ctx, this_value, Bindings(ctx).composition_view));
    if (!view->lease.alive()) {
        throw Exception("composition is no longer live", "");
    }
    if (!view->segmentation) {
        throw Exception("there is no composition in this call", "");
    }
    return view->segmentation;
}

JSValue ReadSegments(JSContext* ctx,
                     JSValueConst this_value,
                     int /*argc*/,
                     JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        auto* view = static_cast<View*>(
            ThisPointer(ctx, this_value, Bindings(ctx).composition_view));
        Segmentation* segmentation = Live(ctx, this_value);
        return SegmentsToArray(ctx, Bindings(ctx), *segmentation, view->lease,
                               segmentation->input())
            .release();
    });
}

JSValue ReadBack(JSContext* ctx,
                 JSValueConst this_value,
                 int /*argc*/,
                 JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        auto* view = static_cast<View*>(
            ThisPointer(ctx, this_value, Bindings(ctx).composition_view));
        Segmentation* segmentation = Live(ctx, this_value);
        if (segmentation->empty()) {
            return JS_NULL;
        }
        const SegmentAnchor anchor{segmentation, segmentation->size() - 1,
                                   nullptr};
        return SegmentToView(ctx, Bindings(ctx).segment_view, anchor,
                             view->lease, segmentation->input())
            .release();
    });
}

JSValue ReadEmpty(JSContext* ctx,
                  JSValueConst this_value,
                  int /*argc*/,
                  JSValueConst* /*argv*/) {
    return Guard(
        ctx, [&] { return JS_NewBool(ctx, Live(ctx, this_value)->empty()); });
}

JSValue ReadCurrentStart(JSContext* ctx,
                         JSValueConst this_value,
                         int /*argc*/,
                         JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        Segmentation* segmentation = Live(ctx, this_value);
        return NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                                  segmentation->input(),
                                  segmentation->GetCurrentStartPosition())))
            .release();
    });
}

JSValue ReadCurrentEnd(JSContext* ctx,
                       JSValueConst this_value,
                       int /*argc*/,
                       JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        Segmentation* segmentation = Live(ctx, this_value);
        return NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                                  segmentation->input(),
                                  segmentation->GetCurrentEndPosition())))
            .release();
    });
}

// Composition::HasFinishedComposition is not exported by a shared rime on
// Windows, so apply rime's rule to the segments it does publish.
bool FinishedComposition(const Segmentation& composition) {
    if (composition.empty()) {
        return false;
    }
    size_t last = composition.size() - 1;
    // A trailing zero-length segment stands for the raw input, not a choice.
    if (last > 0 && composition[last].start == composition[last].end) {
        --last;
    }
    return composition[last].status >= Segment::kSelected;
}

JSValue HasFinishedComposition(JSContext* ctx,
                               JSValueConst this_value,
                               int /*argc*/,
                               JSValueConst* /*argv*/) noexcept {
    return Guard(ctx, [&] {
        return JS_NewBool(ctx, FinishedComposition(*Live(ctx, this_value)));
    });
}

const Getter kGetters[] = {
    {"segments", ReadSegments},     {"back", ReadBack},
    {"empty", ReadEmpty},           {"currentStart", ReadCurrentStart},
    {"currentEnd", ReadCurrentEnd},
};

const Method kMethods[] = {
    {"hasFinishedComposition", HasFinishedComposition, 0},
};

}  // namespace

void RegisterCompositionView(JSContext* ctx, JSClassID* class_id) {
    DefineClass(ctx, "Composition", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyView);
    DefineGetters(ctx, *class_id, kGetters,
                  sizeof(kGetters) / sizeof(kGetters[0]));
}

Value MakeCompositionView(JSContext* ctx,
                          const Classes& classes,
                          Segmentation* segmentation,
                          LeaseRef lease) {
    auto* view = new View{segmentation, std::move(lease)};
    JSValue object = WrapNative(ctx, classes.composition_view, view);
    if (JS_IsException(object)) {
        delete view;
        return Value(ctx, object);
    }
    Value result(ctx, object);
    Freeze(ctx, result.get());
    return result;
}

}  // namespace js
}  // namespace rime
