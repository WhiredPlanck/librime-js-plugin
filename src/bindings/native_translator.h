#pragma once

#include <quickjs.h>

#include <string>

#include "lib/js/value.h"

namespace rime {
class Engine;

namespace js {

struct Classes;

void RegisterNativeTranslator(JSContext* ctx, JSClassID* class_id);
void RegisterNativeTranslatorIterator(JSContext* ctx,
                                      JSAtom iterator_atom,
                                      Classes* classes);

// Wraps a built-in translator so a script can query it for one segment.
JSValue MakeNativeTranslator(JSContext* ctx,
                             const Classes& classes,
                             Engine* engine,
                             const std::string& name,
                             const std::string& name_space);

}  // namespace js
}  // namespace rime
