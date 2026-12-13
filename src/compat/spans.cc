#include "compat/spans.h"

#include <rime/gear/translator_commons.h>

namespace rime {
namespace js {
namespace compat {

std::vector<size_t> CandidateVertices(const an<Candidate>& candidate) {
    if (!candidate) {
        return {};
    }
    const an<Candidate> genuine = Candidate::GetGenuineCandidate(candidate);
    if (const auto phrase = As<Phrase>(genuine)) {
        // Empty when the Phrase has no syllabifier.
        return phrase->spans().vertices();
    }
    return {genuine->start(), genuine->end()};
}

}  // namespace compat
}  // namespace js
}  // namespace rime
