#pragma once

#include <quickjs.h>

#include <string>

#include "lib/js/value.h"

namespace rime {
class Engine;

namespace js {

struct Classes;

void RegisterUserDictionary(JSContext* ctx, JSClassID* class_id);

JSValue MakeUserDictionary(JSContext* ctx,
                           const Classes& classes,
                           const std::string& name);
JSValue MakeUserDictionary(JSContext* ctx,
                           const Classes& classes,
                           Engine* engine,
                           const std::string& name_space);

JSValue UserDictionaryFactory(JSContext* ctx,
                              JSValueConst this_value,
                              int argc,
                              JSValueConst* argv) noexcept;

}  // namespace js
}  // namespace rime
