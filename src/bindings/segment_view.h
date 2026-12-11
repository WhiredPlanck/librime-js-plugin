#pragma once

#include <quickjs.h>

#include <string>

#include "lib/js/call.h"
#include "lib/js/value.h"

namespace rime {

struct Segment;

namespace js {

void RegisterSegmentView(JSContext* ctx, JSClassID* class_id);

// Returns the live segment behind a view class. Throws when the view is stale.
Segment* LiveSegment(JSContext* ctx, JSValueConst value);

// Wraps a segment as a writable view, valid while `lease` is.
Value SegmentToView(JSContext* ctx,
                    JSClassID class_id,
                    const SegmentAnchor& anchor,
                    LeaseRef lease,
                    const std::string& input);

}  // namespace js
}  // namespace rime
