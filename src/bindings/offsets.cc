#include "bindings/offsets.h"

#include <utf8.h>

#include <cstdint>

#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

// Decodes one code point with utfcpp. A malformed or truncated sequence is
// treated as one byte and one code point, which keeps a bad input from looping
// or reading past its end.
uint32_t NextCodePoint(const char*& at, const char* end) {
    const char* start = at;
    try {
        return utf8::next(at, end);
    } catch (const utf8::exception&) {
        at = start + 1;
        return static_cast<unsigned char>(*start);
    }
}

size_t Units(uint32_t code_point) {
    return code_point > 0xffff ? 2 : 1;
}

bool IsJsBoundary(const std::string& text, size_t js_index) {
    const char* begin = text.data();
    const char* end = begin + text.size();
    const char* at = begin;
    size_t units = 0;
    while (at < end) {
        if (units == js_index) {
            return true;
        }
        if (units > js_index) {
            return false;
        }
        units += Units(NextCodePoint(at, end));
    }
    return units == js_index;
}

}  // namespace

size_t Utf8ToJsIndex(const std::string& text, size_t byte_offset) {
    const char* begin = text.data();
    const char* end = begin + text.size();
    const char* stop =
        begin + (byte_offset < text.size() ? byte_offset : text.size());
    size_t units = 0;
    const char* at = begin;
    while (at < stop) {
        const uint32_t code_point = NextCodePoint(at, end);
        if (at > stop) {
            // The offset falls inside this code point; stop at its start.
            break;
        }
        units += Units(code_point);
    }
    return units;
}

size_t JsToUtf8Index(const std::string& text, size_t js_index) {
    const char* begin = text.data();
    const char* end = begin + text.size();
    size_t units = 0;
    const char* at = begin;
    while (at < end) {
        const char* start = at;
        const uint32_t code_point = NextCodePoint(at, end);
        const size_t width = Units(code_point);
        if (units + width > js_index) {
            at = start;
            break;
        }
        units += width;
    }
    return at - begin;
}

size_t JsLength(const std::string& text) {
    return Utf8ToJsIndex(text, text.size());
}

void RequireJsBoundary(const std::string& text,
                       const std::optional<size_t>& js_index,
                       const char* name) {
    if (js_index && !IsJsBoundary(text, *js_index)) {
        throw Exception(
            std::string(name) + " must be on a character boundary in the input",
            "");
    }
}

}  // namespace js
}  // namespace rime
