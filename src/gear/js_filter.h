#pragma once

#include <rime/filter.h>

#include <string>
#include <vector>

#include "gear/gear_base.h"

namespace rime {
namespace js {

// Runs the script's optional `tagsMatch(segment)` and `filter(translation,
// candidates)`. The incoming translation is consumed lazily and may be read
// more than once.
class JsFilter : public Filter, GearBase {
public:
    JsFilter(const Ticket& ticket, an<Host> host);

    an<Translation> Apply(an<Translation> translation,
                          CandidateList* candidates) override;
    bool AppliesToSegment(Segment* segment) override;

private:
    // Decides from the schema's "<identity>/tags" list, for a script that
    // leaves tagsMatch out.
    bool TagsMatch(Segment* segment) const;

    std::vector<std::string> tags_;
    // The segment rime is asking about; Apply has no parameter for it.
    Segment* segment_ = nullptr;
};

}  // namespace js
}  // namespace rime
