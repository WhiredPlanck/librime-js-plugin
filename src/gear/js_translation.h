#pragma once

#include <rime/translation.h>

#include <memory>
#include <string>

#include "bindings/candidate_spec.h"
#include "lib/js/iterable.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

class Host;

// A rime translation backed by a script iterable, used for both translator
// results and filter output. Candidates are pulled one at a time so a large
// dictionary is never materialised.
class JsTranslation : public Translation {
public:
    // The component name only labels console output produced while the
    // iterable runs; the iterable itself belongs to that component.
    JsTranslation(an<Host> host,
                  Value iterable,
                  const CandidateDefaults& defaults,
                  std::string component_name);

    bool Next() override;
    an<Candidate> Peek() override;

private:
    an<Host> host_;
    std::unique_ptr<Iterator> iterator_;
    CandidateDefaults defaults_;
    std::string component_name_;
    an<Candidate> candidate_;
};

}  // namespace js
}  // namespace rime
