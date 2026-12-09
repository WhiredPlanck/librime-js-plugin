#pragma once

#include <quickjs.h>

#include "lib/js/value.h"

namespace rime {
namespace js {

struct Classes;

void RegisterProjection(JSContext* ctx, JSClassID* class_id);

JSValue ProjectionFactory(JSContext* ctx,
                          JSValueConst this_value,
                          int argc,
                          JSValueConst* argv) noexcept;

}  // namespace js
}  // namespace rime
