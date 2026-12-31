#pragma once

#include <rime/translation.h>

#include <memory>
#include <string>

#include "bindings/candidate_spec.h"
#include "gear/js_translation_source.h"
#include "lib/js/input.h"
#include "lib/js/iterable.h"
#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

class Host;

// A rime translation backed by a script iterable, used for both translator
// results and filter output. Candidates are pulled one at a time so a large
// dictionary is never materialised.
class JsTranslation : public Translation {
public:
    // The identity only labels console output produced while the iterable
    // runs; the iterable itself belongs to that component. `lease` bounds the
    // views a filter handed out, and is revoked when this translation dies.
    // A filter result also gets its input tee: if the script fails part-way,
    // what it consumed is replayed instead of being lost.
    JsTranslation(an<Host> host,
                  Value iterable,
                  const CandidateDefaults& defaults,
                  std::string identity,
                  SharedLease lease,
                  EntryKind kind,
                  SegmentAnchor anchor,
                  CallStack::KeepFunction keep,
                  SharedInput input,
                  std::shared_ptr<Tee> fallback = nullptr);

    ~JsTranslation() override;

    bool Next() override;
    an<Candidate> Peek() override;

private:
    bool NextFromScript();
    bool NextFromFallback();

    an<Host> host_;
    std::unique_ptr<Iterator> iterator_;
    CandidateDefaults defaults_;
    std::string identity_;
    SharedInput input_;
    SharedLease lease_;
    EntryKind kind_;
    SegmentAnchor anchor_;
    CallStack::KeepFunction keep_;
    std::shared_ptr<Tee> fallback_;
    // How many candidates this translation already served, and where the
    // replay starts once the script has failed.
    size_t served_ = 0;
    size_t replay_position_ = 0;
    bool failed_ = false;
    an<Candidate> candidate_;
};

}  // namespace js
}  // namespace rime
