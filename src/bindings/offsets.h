#pragma once

#include <cstddef>
#include <string>

namespace rime {
namespace js {

// rime reports positions as byte offsets into a UTF-8 string, while a script
// sees a JavaScript string, whose indices count UTF-16 code units. These
// helpers convert at the boundary with utfcpp's decoder; every offset a script
// can read or write goes through them.
size_t Utf8ToJsIndex(const std::string& text, size_t byte_offset);
size_t JsToUtf8Index(const std::string& text, size_t js_index);
size_t JsLength(const std::string& text);

}  // namespace js
}  // namespace rime