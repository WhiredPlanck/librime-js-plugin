#pragma once

#include <cstddef>
#include <string>

#include <rime/candidate.h>
#include <rime/dict/vocabulary.h>

namespace rime {
namespace js {
namespace compat {

// Builds the native Phrase candidate that rime's Memory learns into the
// dictionary with the given language name. The candidate owns the Language
// instance Phrase borrows.
an<Candidate> MakeLearnableCandidate(const std::string& language,
                                     const std::string& type,
                                     size_t start,
                                     size_t end,
                                     double quality,
                                     const DictEntry& entry);

}  // namespace compat
}  // namespace js
}  // namespace rime
