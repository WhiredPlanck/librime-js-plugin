#pragma once

#include <rime/commit_history.h>

#include <string>

namespace rime {
namespace js {
namespace test {

// CommitHistory::repr() is not exported from a shared rime, so build the same
// text from the public list. Only test diagnostics use it.
inline std::string CommitHistoryText(const CommitHistory& history) {
    std::string text;
    for (const CommitRecord& record : history) {
        text += "[" + record.type + "]" + record.text;
    }
    return text;
}

}  // namespace test
}  // namespace js
}  // namespace rime