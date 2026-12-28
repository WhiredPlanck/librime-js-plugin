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
    const size_t start = candidate->start();
    const size_t end = candidate->end();
    if (const auto phrase = As<Phrase>(genuine)) {
        const std::vector<size_t> vertices = phrase->spans().vertices();
        // Empty when the Phrase has no syllabifier.
        if (vertices.size() < 2) {
            return vertices;
        }
        if (vertices.front() == start && vertices.back() == end) {
            return vertices;
        }
        std::vector<size_t> clipped{start};
        for (size_t vertex : vertices) {
            if (vertex > start && vertex < end) {
                clipped.push_back(vertex);
            }
        }
        clipped.push_back(end);
        return clipped;
    }
    return {start, end};
}

}  // namespace compat
}  // namespace js
}  // namespace rime
