#pragma once

#include <memory>
#include <string>
#include <utility>

namespace rime {
namespace js {

// Shared composition input for candidate and segment views. A menu of
// candidates carries one copy per filter or translator call instead of one
// copy per view.
using SharedInput = std::shared_ptr<const std::string>;

inline SharedInput MakeSharedInput(std::string input) {
    return std::make_shared<const std::string>(std::move(input));
}

}  // namespace js
}  // namespace rime
