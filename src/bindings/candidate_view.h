#pragma once

#include <quickjs.h>

#include <cstddef>
#include <optional>
#include <string>

#include <rime/candidate.h>

#include "lib/js/input.h"
#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

// The native query a candidate came from: the query input and the byte offset
// in the composition input where the queried segment began.
struct QueryOrigin {
    std::string input;
    size_t segment_start = 0;
};

// A half-open range in JavaScript string indices into QueryOrigin::input.
struct QueryRange {
    size_t start = 0;
    size_t end = 0;
};

// Maps a native candidate's byte range into its query input. Returns no range
// when the candidate's range falls outside the query input or splits a UTF-8
// character.
std::optional<QueryRange> QueryRangeFor(const an<Candidate>& candidate,
                                        const QueryOrigin& origin);

// Registers the class behind CandidateToView.
void RegisterCandidateView(JSContext* ctx, JSClassID* class_id);

// Wraps a candidate as a live view. The view is only valid while `lease` is,
// which is the call that produced it. `query_range` is the candidate's source
// span in its native query, if any.
Value CandidateToView(JSContext* ctx,
                      JSClassID class_id,
                      const an<Candidate>& candidate,
                      LeaseRef lease,
                      SharedInput input,
                      std::optional<QueryRange> query_range = std::nullopt);

// Returns the candidate behind a view, or nullptr when the value is not one.
// Throws when the view outlived its lease.
an<Candidate> CandidateFromView(JSValueConst value, JSClassID class_id);

bool IsCandidateView(JSValueConst value, JSClassID class_id);

}  // namespace js
}  // namespace rime
