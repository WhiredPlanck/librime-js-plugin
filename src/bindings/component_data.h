#pragma once

#include <quickjs.h>

namespace rime {
namespace js {

struct Classes;

void RegisterComponentData(JSContext* ctx, JSClassID* class_id);

// Opens the component's private data directory. The directory is scoped to the
// schema or to the user and lives outside Rime's user dictionaries.
JSValue ComponentDataFactory(JSContext* ctx,
                             JSValueConst this_value,
                             int argc,
                             JSValueConst* argv) noexcept;

}  // namespace js
}  // namespace rime
