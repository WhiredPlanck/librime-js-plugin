#pragma once

#include <quickjs.h>

#include <rime/key_event.h>
#include <rime/segmentation.h>

#include "lib/js/value.h"

namespace rime {
namespace js {

// The host-input objects scripts receive. They are plain data: by the time a
// handler runs, mutating them has no effect on the composition.
Value SegmentToValue(JSContext* ctx, const Segment& segment);
Value SegmentationToValue(JSContext* ctx, const Segmentation& segmentation);
Value KeyEventToValue(JSContext* ctx, const KeyEvent& key_event);

}  // namespace js
}  // namespace rime
