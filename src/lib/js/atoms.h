#pragma once

#include <quickjs.h>

namespace rime {
namespace js {

// Property names the bridge reads and writes on every candidate or handler
// call. They are created once per runtime so hot paths do not look them up
// through JS_GetPropertyStr/JS_SetPropertyStr each time. The list drives the
// field declarations, interning and cleanup so they cannot drift apart.
#define RIME_JS_ATOMS(X)           \
    X(next, "next")                \
    X(return_, "return")           \
    X(done, "done")                \
    X(value, "value")              \
                                   \
    X(text, "text")                \
    X(comment, "comment")          \
    X(preedit, "preedit")          \
    X(quality, "quality")          \
    X(type, "type")                \
    X(start, "start")              \
    X(end, "end")                  \
    X(language, "language")        \
    X(weight, "weight")            \
    X(commit_count, "commitCount") \
                                   \
    X(create, "create")            \
    X(translate, "translate")      \
    X(filter, "filter")            \
    X(tags_match, "tagsMatch")     \
    X(process, "process")          \
    X(segment, "segment")          \
    X(dispose, "dispose")          \
                                   \
    X(engine, "engine")            \
    X(name, "name")                \
    X(namespace_, "namespace")     \
    X(kind, "kind")

struct Atoms {
#define RIME_JS_ATOM_FIELD(field, name) JSAtom field = JS_ATOM_NULL;
    RIME_JS_ATOMS(RIME_JS_ATOM_FIELD)
#undef RIME_JS_ATOM_FIELD
};

const Atoms& AtomsOf(JSContext* ctx);

}  // namespace js
}  // namespace rime
