#include "compat/candidate.h"

#include <utility>

#include <rime/dict/dictionary.h>
#include <rime/gear/translator_commons.h>
#include <rime/language.h>

namespace rime {
namespace js {
namespace compat {
namespace {

class PhraseWithOwnedLanguage : public Phrase {
public:
    PhraseWithOwnedLanguage(std::string language,
                            const std::string& type,
                            size_t start,
                            size_t end,
                            const an<DictEntry>& entry)
        : Phrase(nullptr, type, start, end, entry),
          owned_language_(std::move(language)) {
        // Phrase borrows its Language pointer; point it at the owned copy.
        language_ = &owned_language_;
    }

private:
    Language owned_language_;
};

}  // namespace

CandidateKind ClassifyCandidate(const an<Candidate>& candidate) {
    if (!candidate) {
        return CandidateKind::kOther;
    }
    if (dynamic_cast<Sentence*>(candidate.get())) {
        return CandidateKind::kSentence;
    }
    if (dynamic_cast<Phrase*>(candidate.get())) {
        return CandidateKind::kPhrase;
    }
    if (dynamic_cast<SimpleCandidate*>(candidate.get())) {
        return CandidateKind::kSimple;
    }
    if (dynamic_cast<ShadowCandidate*>(candidate.get())) {
        return CandidateKind::kShadow;
    }
    if (dynamic_cast<UniquifiedCandidate*>(candidate.get())) {
        return CandidateKind::kUniquified;
    }
    return CandidateKind::kOther;
}

std::optional<CandidatePhraseInfo> CandidatePhrase(
    const an<Candidate>& candidate) {
    if (!candidate) {
        return std::nullopt;
    }
    const auto* phrase = dynamic_cast<Phrase*>(candidate.get());
    if (!phrase) {
        return std::nullopt;
    }
    CandidatePhraseInfo info;
    if (phrase->language()) {
        info.has_language = true;
        info.language = phrase->language()->name();
    }
    info.weight = phrase->weight();
    info.commit_count = phrase->entry().commit_count;
    return info;
}

std::optional<std::vector<std::string>> DecodeCandidateSpellings(
    const an<Dictionary>& dictionary,
    const an<Candidate>& candidate) {
    if (!dictionary || !candidate) {
        return std::nullopt;
    }
    const an<Candidate> genuine = Candidate::GetGenuineCandidate(candidate);
    const auto* phrase = dynamic_cast<Phrase*>(genuine.get());
    if (!phrase) {
        return std::nullopt;
    }
    std::vector<std::string> spellings;
    if (!dictionary->Decode(phrase->code(), &spellings)) {
        return std::nullopt;
    }
    return spellings;
}

an<Candidate> MakeLearnableCandidate(const std::string& language,
                                     const std::string& type,
                                     size_t start,
                                     size_t end,
                                     double quality,
                                     const DictEntry& entry) {
    auto entry_copy = New<DictEntry>(entry);
    auto candidate =
        New<PhraseWithOwnedLanguage>(language, type, start, end, entry_copy);
    candidate->set_quality(quality);
    return candidate;
}

}  // namespace compat
}  // namespace js
}  // namespace rime
