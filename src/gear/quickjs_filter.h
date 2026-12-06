#pragma once

#include <rime/filter.h>
#include <rime/gear/filter_commons.h>
#include <rime/segmentation.h>

#include "gear/gear_base.h"

namespace rime {
namespace js {

// Runs the script's optional `tagsMatch(segment)` and `filter(translation,
// candidates)`. The incoming translation is consumed lazily.
class QuickJSFilter : public Filter, TagMatching, GearBase {
public:
    QuickJSFilter(const Ticket& ticket, an<Host> host);

    an<Translation> Apply(an<Translation> translation,
                          CandidateList* candidates) override;
    bool AppliesToSegment(Segment* segment) override;
};

}  // namespace js
}  // namespace rime
