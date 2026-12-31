#pragma once

#include <quickjs.h>

#include <rime/key_event.h>
#include <rime/segmentation.h>

#include "lib/js/input.h"
#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

struct Classes;

// The host-input objects scripts receive. The segments are live views; a key
// event is a copy, because nothing can be written back to it.
Value SegmentsToArray(JSContext* ctx,
                      const Classes& classes,
                      Segmentation& segmentation,
                      LeaseRef lease,
                      SharedInput input);
Value SegmentationToValue(JSContext* ctx,
                          const Classes& classes,
                          Segmentation& segmentation,
                          LeaseRef lease,
                          SharedInput input);
Value KeyEventToValue(JSContext* ctx, const KeyEvent& key_event);

// Parses a key name ("grave", "`", "Control+j") the way rime does, so a script
// comparing against a schema's "accept" string does not carry a copy of the
// keysym table. Returns null when the name is not a key.
JSValue ParseKey(JSContext* ctx,
                 JSValueConst /*this_value*/,
                 int argc,
                 JSValueConst* argv) noexcept;

// Parses a key sequence ("{Up}a", "Control+j") into an array of KeyInfo, or
// null when rime rejects it. This is the syntax a schema writes in
// send_sequence, so a component does not reimplement it.
JSValue ParseSequence(JSContext* ctx,
                      JSValueConst /*this_value*/,
                      int argc,
                      JSValueConst* argv) noexcept;

}  // namespace js
}  // namespace rime
