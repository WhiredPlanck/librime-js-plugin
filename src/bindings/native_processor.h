#pragma once

#include <quickjs.h>

#include <string>

#include "lib/js/value.h"

namespace rime {
class Engine;

namespace js {

struct Classes;

void RegisterNativeProcessor(JSContext* ctx, JSClassID* class_id);

// Wraps a built-in processor so a script can run it and inspect the result.
JSValue MakeNativeProcessor(JSContext* ctx,
                            const Classes& classes,
                            Engine* engine,
                            const std::string& name,
                            const std::string& name_space);

}  // namespace js
}  // namespace rime
