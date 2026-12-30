#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <rime/candidate.h>
#include <rime/dict/vocabulary.h>

namespace rime {

class Dictionary;

namespace js {
namespace compat {

// The concrete native candidate class, in rime's dynamic-type order.
enum class CandidateKind {
    kSentence,
    kPhrase,
    kSimple,
    kShadow,
    kUniquified,
    kOther,
};

CandidateKind ClassifyCandidate(const an<Candidate>& candidate);

// Read-only Phrase metadata; absent when the candidate is not a native Phrase.
struct CandidatePhraseInfo {
    bool has_language = false;
    std::string language;
    double weight = 0.0;
    int commit_count = 0;
};

std::optional<CandidatePhraseInfo> CandidatePhrase(
    const an<Candidate>& candidate);

// Decodes the code of a candidate's genuine Phrase through `dictionary`.
// Returns null when the candidate has no genuine Phrase or its code cannot be
// decoded by that dictionary.
std::optional<std::vector<std::string>> DecodeCandidateSpellings(
    const an<Dictionary>& dictionary,
    const an<Candidate>& candidate);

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
