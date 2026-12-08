#pragma once

#include "bindings/rime_module.h"
#include "lib/js/runtime.h"

namespace rime {
namespace js {

// Process-wide JavaScript host: one runtime, and the native classes registered
// on it. There is one of these per plugin instance.
class Host {
public:
    Host();

    Runtime* runtime() { return &runtime_; }
    const Classes& classes() const { return classes_; }

private:
    // Declared before the runtime: the runtime's finalizers reach for it while
    // they run, which is during the runtime's own destruction.
    Classes classes_;
    Runtime runtime_;
};

}  // namespace js
}  // namespace rime
