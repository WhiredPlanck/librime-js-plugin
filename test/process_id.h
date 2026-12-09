#pragma once

#include <string>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace rime {
namespace js {
namespace test {

// The test tree uses this where several test binaries may run in parallel.
inline std::string CurrentProcessId() {
#ifdef _WIN32
    return std::to_string(_getpid());
#else
    return std::to_string(getpid());
#endif
}

}  // namespace test
}  // namespace js
}  // namespace rime