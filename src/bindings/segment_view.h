#pragma once

#include <quickjs.h>

#include <cstddef>
#include <string>

#include <rime/candidate.h>

#include "lib/js/call.h"
#include "lib/js/input.h"
#include "lib/js/value.h"

namespace rime {

struct Segment;

namespace js {

void RegisterSegmentView(JSContext* ctx, JSClassID* class_id);

// Returns the live segment behind a view class. Throws when the view is stale.
Segment* LiveSegment(JSContext* ctx, JSValueConst value);

// Returns the candidate at index in the segment's menu, or nullptr. Prepares
// the menu the way rime's own Menu::GetCandidateAt does.
an<Candidate> SegmentCandidateAt(const Segment* segment, size_t index);

// Wraps a segment as a writable view, valid while `lease` is.
Value SegmentToView(JSContext* ctx,
                    JSClassID class_id,
                    const SegmentAnchor& anchor,
                    LeaseRef lease,
                    SharedInput input);

}  // namespace js
}  // namespace rime
