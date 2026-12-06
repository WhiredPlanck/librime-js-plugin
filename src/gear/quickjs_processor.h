#pragma once

#include <rime/key_event.h>
#include <rime/processor.h>

#include "gear/gear_base.h"

namespace rime {
namespace js {

// Runs the script's `process(key)` and maps its string result back onto the
// engine's process result.
class QuickJSProcessor : public Processor, GearBase {
public:
    QuickJSProcessor(const Ticket& ticket, an<Host> host);

    ProcessResult ProcessKeyEvent(const KeyEvent& key_event) override;
};

}  // namespace js
}  // namespace rime
