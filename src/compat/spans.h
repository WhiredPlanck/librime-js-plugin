#pragma once

#include <cstddef>
#include <vector>

#include <rime/candidate.h>

namespace rime {
namespace js {
namespace compat {

// The syllable vertices of a candidate, as byte offsets into its input. A
// candidate that is not a Phrase has one span covering [start, end); a Phrase
// without a syllabifier has no vertices.
std::vector<size_t> CandidateVertices(const an<Candidate>& candidate);

}  // namespace compat
}  // namespace js
}  // namespace rime
