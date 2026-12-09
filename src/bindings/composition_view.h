#pragma once

#include <quickjs.h>

#include <rime/segmentation.h>

#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

struct Classes;

// A read-only view of the live composition. The composition itself is a
// Segmentation; scripts may inspect it but never replace it or reach its menu.
Value MakeCompositionView(JSContext* ctx,
                          const Classes& classes,
                          Segmentation* segmentation,
                          LeaseRef lease);

}  // namespace js
}  // namespace rime
