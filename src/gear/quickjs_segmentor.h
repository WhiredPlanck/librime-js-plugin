#pragma once

#include <rime/segmentation.h>
#include <rime/segmentor.h>

#include "gear/gear_base.h"

namespace rime {
namespace js {

// Runs the script's `segment(segmentation)`. The script describes the segments
// to add and lets the host apply them, so it never has to know about Forward()
// or Trim().
class QuickJSSegmentor : public Segmentor, GearBase {
public:
    QuickJSSegmentor(const Ticket& ticket, an<Host> host);

    bool Proceed(Segmentation* segmentation) override;
};

}  // namespace js
}  // namespace rime
