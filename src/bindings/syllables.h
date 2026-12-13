#pragma once

#include <quickjs.h>

#include <cstddef>
#include <string>
#include <vector>

#include "lib/js/value.h"

namespace rime {
namespace js {

// A JavaScript array of half-open {start, end} spans in JavaScript string
// indices. An empty array when there are fewer than two vertices.
Value SyllablesToValue(JSContext* ctx,
                       const std::vector<size_t>& vertices,
                       const std::string& input);

}  // namespace js
}  // namespace rime
