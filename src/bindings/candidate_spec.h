#pragma once

#include <quickjs.h>

#include <rime/candidate.h>

#include <string>

#include "lib/js/value.h"

namespace rime {
namespace js {

// What a script may omit on a candidate; the host fills it in from the segment
// the candidates belong to.
struct CandidateDefaults {
    size_t start = 0;
    size_t end = 0;
    std::string type;
};

// Plain object scripts see: text, comment, preedit, quality, type, start, end.
Value CandidateToValue(JSContext* ctx,
                       const an<Candidate>& candidate,
                       const std::string& input);

// Reads a candidate from a view, a spec object, or a bare string shorthand for
// `{ text }`. Throws on a missing text.
an<Candidate> CandidateFromValue(JSContext* ctx,
                                 JSValueConst value,
                                 const CandidateDefaults& defaults,
                                 JSClassID view_class,
                                 const std::string& input);

}  // namespace js
}  // namespace rime
