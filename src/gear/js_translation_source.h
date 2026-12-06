#pragma once

#include <quickjs.h>

#include <rime/translation.h>

#include "bindings/rime_module.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

// Registers the classes that back MakeTranslationIterable. Class ids are
// runtime scoped, so this runs once per host.
void RegisterTranslationIterable(JSContext* ctx,
                                 JSAtom iterator_atom,
                                 JSClassID* iterable_id,
                                 JSClassID* iterator_id);

// Exposes a C++ translation as a JS iterable, so a filter can consume it
// lazily with `for (const candidate of translation)`.
JSValue MakeTranslationIterable(JSContext* ctx,
                                const Classes& classes,
                                an<Translation> translation);

}  // namespace js
}  // namespace rime
