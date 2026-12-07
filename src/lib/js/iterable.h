#pragma once

#include <quickjs.h>

#include "lib/js/runtime.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

// Gets the iterator of a script iterable and pulls items from it. Any script
// error propagates as an Exception.
class Iterator {
public:
    Iterator(Runtime* runtime, JSValueConst iterable);
    // Closes the iterator when it was not exhausted, so a generator that was
    // abandoned still runs its `finally` blocks and releases `using` bindings.
    ~Iterator();

    Iterator(const Iterator&) = delete;
    Iterator& operator=(const Iterator&) = delete;

    // Returns false once the iterable is exhausted. On success `*item` owns the
    // next value.
    bool Next(Value* item);

private:
    Runtime* runtime_;
    JSContext* ctx_;
    Value next_;
    Value iterator_;
    bool done_ = false;
};

}  // namespace js
}  // namespace rime
