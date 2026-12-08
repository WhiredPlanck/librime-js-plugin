#include "gear/js_processor.h"

#include <rime/common.h>

#include "bindings/input_spec.h"
#include "host.h"

namespace rime {
namespace js {
namespace {

// The script returns the name of the result so that a typo is caught here
// instead of silently becoming kNoop.
ProcessResult ParseResult(JSContext* ctx, JSValueConst value) {
    if (JS_IsUndefined(value) || JS_IsNull(value)) {
        return kNoop;
    }
    if (!JS_IsString(value)) {
        throw Exception("process() must return a string", "");
    }
    const std::string result = ToString(ctx, value);
    if (result == "accepted") {
        return kAccepted;
    }
    if (result == "rejected") {
        return kRejected;
    }
    if (result == "noop") {
        return kNoop;
    }
    throw Exception("process() returned unknown result '" + result +
                        "', expected 'accepted', 'rejected' or 'noop'",
                    "");
}

}  // namespace

JsProcessor::JsProcessor(const Ticket& ticket, an<Host> host)
    : Processor(ticket), GearBase(ticket, std::move(host)) {}

ProcessResult JsProcessor::ProcessKeyEvent(const KeyEvent& key_event) {
    if (!ready()) {
        return kNoop;
    }
    Runtime::Access access(runtime());
    JSContext* ctx = access.context();
    try {
        Frame frame(*this, EntryKind::processor);
        Value key_value = KeyEventToValue(ctx, key_event);
        JSValueConst argv[] = {key_value.get()};
        Value result = CallHandler("process", 1, argv);
        if (result.empty()) {
            return kNoop;
        }
        return ParseResult(ctx, result.get());
    } catch (const std::exception& error) {
        LOG(ERROR) << "js: processor '" << identity()
                   << "' failed: " << error.what() << ErrorStack(error);
        return kNoop;
    }
}

}  // namespace js
}  // namespace rime
