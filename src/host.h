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
    Runtime runtime_;
    Classes classes_;
};

}  // namespace js
}  // namespace rime
