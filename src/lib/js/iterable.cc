#include "lib/js/iterable.h"

#include <rime/common.h>

namespace rime {
namespace js {

Iterator::Iterator(Runtime* runtime, JSValueConst iterable)
    : runtime_(runtime), ctx_(runtime->context()) {
    const Atoms& atoms = runtime->atoms();
    Value method = GetProperty(ctx_, iterable, runtime->iterator_atom());
    if (!JS_IsFunction(ctx_, method.get())) {
        throw Exception("value is not iterable", "");
    }
    iterator_ = Call(ctx_, method.get(), iterable, 0, nullptr);
    if (!JS_IsObject(iterator_.get())) {
        throw Exception("iterator method did not return an object", "");
    }
    next_ = GetProperty(ctx_, iterator_.get(), atoms.next);
    if (!JS_IsFunction(ctx_, next_.get())) {
        throw Exception("iterator has no next() method", "");
    }
}

Iterator::~Iterator() {
    if (done_ || iterator_.empty()) {
        return;
    }
    try {
        Runtime::Access access(runtime_);
        Value method =
            GetProperty(ctx_, iterator_.get(), runtime_->atoms().return_);
        if (JS_IsFunction(ctx_, method.get())) {
            Call(ctx_, method.get(), iterator_.get(), 0, nullptr);
        }
    } catch (const std::exception& error) {
        // A throwing `finally` must not escape a destructor.
        LOG(WARNING) << "js: closing an abandoned iterator failed: "
                     << error.what() << ErrorStack(error);
    }
}

bool Iterator::Next(Value* item) {
    try {
        Value result = Call(ctx_, next_.get(), iterator_.get(), 0, nullptr);
        if (!JS_IsObject(result.get())) {
            throw Exception("iterator result is not an object", "");
        }
        const Atoms& atoms = runtime_->atoms();
        if (ToBool(ctx_, GetProperty(ctx_, result.get(), atoms.done).get())) {
            done_ = true;
            return false;
        }
        *item = GetProperty(ctx_, result.get(), atoms.value);
        return true;
    } catch (...) {
        // A throwing next() leaves nothing to close, and attempting to would
        // replace the original error with a second one.
        done_ = true;
        throw;
    }
}

}  // namespace js
}  // namespace rime
