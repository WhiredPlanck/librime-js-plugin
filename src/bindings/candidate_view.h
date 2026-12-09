#pragma once

#include <quickjs.h>

#include <string>

#include <rime/candidate.h>

#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

// Registers the class behind CandidateToView.
void RegisterCandidateView(JSContext* ctx, JSClassID* class_id);

// Wraps a candidate as a live view. The view is only valid while `lease` is,
// which is the call that produced it.
Value CandidateToView(JSContext* ctx,
                      JSClassID class_id,
                      const an<Candidate>& candidate,
                      LeaseRef lease,
                      const std::string& input);

// Returns the candidate behind a view, or nullptr when the value is not one.
// Throws when the view outlived its lease.
an<Candidate> CandidateFromView(JSValueConst value, JSClassID class_id);

bool IsCandidateView(JSValueConst value, JSClassID class_id);

}  // namespace js
}  // namespace rime
