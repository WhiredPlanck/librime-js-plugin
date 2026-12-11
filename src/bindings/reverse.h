#pragma once

#include <quickjs.h>

#include <string>

#include "lib/js/value.h"

namespace rime {
namespace js {

struct Classes;

void RegisterReverse(JSContext* ctx, JSClassID* class_id);

// Opens the reverse lookup dictionary `name` for this process. The component
// registry owns the file pool; the handle owns one dictionary wrapper.
JSValue MakeReverse(JSContext* ctx,
                    const Classes& classes,
                    const std::string& name);

// The rime module's reverse(name) entry point.
JSValue ReverseFactory(JSContext* ctx,
                       JSValueConst this_value,
                       int argc,
                       JSValueConst* argv) noexcept;

// The rime module's reverseFile(file) entry point.
JSValue ReverseFileFactory(JSContext* ctx,
                           JSValueConst this_value,
                           int argc,
                           JSValueConst* argv) noexcept;

}  // namespace js
}  // namespace rime