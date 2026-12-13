#include "bindings/syllables.h"

#include "bindings/offsets.h"

namespace rime {
namespace js {

Value SyllablesToValue(JSContext* ctx,
                       const std::vector<size_t>& vertices,
                       const std::string& input) {
    Value spans = NewArray(ctx);
    for (size_t i = 1; i < vertices.size(); ++i) {
        Value span = NewObject(ctx);
        SetProperty(ctx, span.get(), "start",
                    NewNumber(ctx, static_cast<double>(
                                       Utf8ToJsIndex(input, vertices[i - 1])))
                        .get());
        SetProperty(ctx, span.get(), "end",
                    NewNumber(ctx, static_cast<double>(
                                       Utf8ToJsIndex(input, vertices[i])))
                        .get());
        SetElement(ctx, spans.get(), static_cast<uint32_t>(i - 1), span.get());
    }
    return spans;
}

}  // namespace js
}  // namespace rime
