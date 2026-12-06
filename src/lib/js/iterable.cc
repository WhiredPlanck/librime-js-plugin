#include "lib/js/iterable.h"

namespace rime {
namespace js {

Iterator::Iterator(JSContext* ctx, JSAtom iterator_atom, JSValueConst iterable)
    : ctx_(ctx) {
    Value method = GetProperty(ctx, iterable, iterator_atom);
    if (!JS_IsFunction(ctx, method.get())) {
        throw Exception("value is not iterable", "");
    }
    iterator_ = Call(ctx, method.get(), iterable, 0, nullptr);
    if (!JS_IsObject(iterator_.get())) {
        throw Exception("iterator method did not return an object", "");
    }
    next_ = GetProperty(ctx, iterator_.get(), "next");
    if (!JS_IsFunction(ctx, next_.get())) {
        throw Exception("iterator has no next() method", "");
    }
}

bool Iterator::Next(Value* item) {
    Value result = Call(ctx_, next_.get(), iterator_.get(), 0, nullptr);
    if (!JS_IsObject(result.get())) {
        throw Exception("iterator result is not an object", "");
    }
    if (ToBool(ctx_, GetProperty(ctx_, result.get(), "done").get())) {
        return false;
    }
    *item = GetProperty(ctx_, result.get(), "value");
    return true;
}

}  // namespace js
}  // namespace rime
