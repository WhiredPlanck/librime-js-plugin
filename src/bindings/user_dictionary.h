#pragma once

#include <quickjs.h>

#include <string>

#include "lib/js/value.h"

namespace rime {
namespace js {

struct Classes;

void RegisterUserDictionary(JSContext* ctx, JSClassID* class_id);

JSValue MakeUserDictionary(JSContext* ctx,
                           const Classes& classes,
                           const std::string& name);

JSValue UserDictionaryFactory(JSContext* ctx,
                              JSValueConst this_value,
                              int argc,
                              JSValueConst* argv) noexcept;

}  // namespace js
}  // namespace rime
