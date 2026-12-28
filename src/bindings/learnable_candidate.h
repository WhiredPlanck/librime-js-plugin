#pragma once

#include <quickjs.h>

#include <rime/candidate.h>
#include <rime/common.h>

#include <string>

#include "bindings/candidate_spec.h"
#include "lib/js/value.h"

namespace rime {

class Dictionary;

namespace js {

// Registers the opaque value returned by UserDictionary.candidate().
void RegisterLearnableCandidate(JSContext* ctx, JSClassID* class_id);

// Builds an opaque candidate output that becomes a native Phrase bound to
// `language` when a translator or filter yields it.
Value MakeLearnableCandidate(JSContext* ctx,
                             JSClassID class_id,
                             const std::string& language,
                             JSValueConst spec,
                             const an<Dictionary>& dictionary);

bool IsLearnableCandidate(JSValueConst value, JSClassID class_id);

// Materialises a learnable candidate at yield time, after the segment's
// defaults and composition input are known.
an<Candidate> LearnableCandidateFromValue(JSContext* ctx,
                                          JSValueConst value,
                                          JSClassID class_id,
                                          const CandidateDefaults& defaults,
                                          const std::string& input);

}  // namespace js
}  // namespace rime
