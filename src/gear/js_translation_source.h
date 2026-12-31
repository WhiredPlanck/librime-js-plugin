#pragma once

#include <quickjs.h>

#include <string>

#include <memory>
#include <vector>

#include <rime/candidate.h>
#include <rime/translation.h>

#include "bindings/rime_module.h"
#include "lib/js/input.h"
#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

// A rime translation is single-pass, so the tee is what a filter reads from.
// It keeps every candidate it pulled: iterating the filter input again
// continues where the previous loop stopped, and a filter that gives nothing
// back is replaced by a translation that replays the record from the start.
struct Tee {
    an<Translation> upstream;
    std::vector<an<Candidate>> seen;
    size_t position = 0;
    // The composition input the candidates' byte offsets refer to.
    SharedInput input;
};

// Returns the candidate at `position`, pulling from the upstream when the
// record runs out, and advances `position`. Null when both are finished.
an<Candidate> PullFromTee(Tee& tee, size_t& position);

// Exposes the tee as a translation again, for when the script gave nothing
// back: the menu still sees every candidate, starting from the first.
an<Translation> MakeTeeTranslation(std::shared_ptr<Tee> tee);

// Registers the classes that back MakeTranslationIterable. Class ids are
// runtime scoped, so this runs once per host.
void RegisterTranslationIterable(JSContext* ctx,
                                 JSAtom iterator_atom,
                                 Classes& classes);

// Exposes a C++ translation as a JS iterable, so a filter can consume it
// lazily with `for (const candidate of translation)`. Iterating it again
// continues after the candidates already read.
JSValue MakeTranslationIterable(JSContext* ctx,
                                const Classes& classes,
                                std::shared_ptr<Tee> tee,
                                LeaseRef lease);

}  // namespace js
}  // namespace rime
