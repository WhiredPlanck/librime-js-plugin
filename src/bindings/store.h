#pragma once

#include <quickjs.h>

#include <string>

#include "lib/js/value.h"

namespace rime {
namespace js {

struct Classes;

void RegisterStore(JSContext* ctx, JSClassID* class_id);

// Opens a component-owned key/value store under the user data directory. The
// store keeps JSON values and is written through on every change, so a restart
// sees the same entries.
JSValue MakeStore(JSContext* ctx,
                  const Classes& classes,
                  const std::string& name);

JSValue StoreFactory(JSContext* ctx,
                     JSValueConst this_value,
                     int argc,
                     JSValueConst* argv) noexcept;

}  // namespace js
}  // namespace rime