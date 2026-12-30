#pragma once

#include <quickjs.h>

namespace rime {
namespace js {

void RegisterOpencc(JSContext* ctx, JSClassID* class_id);

JSValue OpenccFactory(JSContext* ctx,
                      JSValueConst this_value,
                      int argc,
                      JSValueConst* argv) noexcept;

}  // namespace js
}  // namespace rime
