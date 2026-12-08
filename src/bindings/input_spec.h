#pragma once

#include <quickjs.h>

#include <rime/key_event.h>
#include <rime/segmentation.h>

#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

struct Classes;

// The host-input objects scripts receive. The segments are live views; a key
// event is a copy, because nothing can be written back to it.
Value SegmentationToValue(JSContext* ctx,
                          const Classes& classes,
                          Segmentation& segmentation,
                          LeaseRef lease);
Value KeyEventToValue(JSContext* ctx, const KeyEvent& key_event);

}  // namespace js
}  // namespace rime
