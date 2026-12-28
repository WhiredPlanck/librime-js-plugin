#include "compat/candidate.h"

#include <utility>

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
