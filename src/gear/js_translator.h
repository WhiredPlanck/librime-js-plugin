#pragma once

#include <rime/segmentation.h>
#include <rime/translation.h>
#include <rime/translator.h>

#include "gear/gear_base.h"

namespace rime {
namespace js {

// Runs the script's `translate(input, segment)` and streams the candidates it
// yields.
class JsTranslator : public Translator, GearBase {
public:
    JsTranslator(const Ticket& ticket, an<Host> host);

    an<Translation> Query(const string& input, const Segment& segment) override;
};

}  // namespace js
}  // namespace rime
