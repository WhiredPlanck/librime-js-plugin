#pragma once

#include <quickjs.h>

#include "lib/js/value.h"

namespace rime {
namespace js {

// Gets the iterator of a script iterable and pulls items from it. Any script
// error propagates as an Exception.
class Iterator {
public:
    Iterator(JSContext* ctx, JSAtom iterator_atom, JSValueConst iterable);

    Iterator(const Iterator&) = delete;
    Iterator& operator=(const Iterator&) = delete;

    // Returns false once the iterable is exhausted. On success `*item` owns the
    // next value.
    bool Next(Value* item);

private:
    JSContext* ctx_;
    Value next_;
    Value iterator_;
};

}  // namespace js
}  // namespace rime
