#include "bindings/native_processor.h"

#include <rime/engine.h>
#include <rime/key_event.h>
#include <rime/processor.h>
#include <rime/schema.h>
#include <rime/ticket.h>

#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

using Native = an<Processor>;

Native Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<Native>(ctx, this_value,
                                Bindings(ctx).native_processor, "processor");
}

KeyEvent ToKeyEvent(JSContext* ctx, JSValueConst value) {
    if (JS_IsString(value)) {
        return KeyEvent(ToString(ctx, value));
    }
    if (!JS_IsObject(value)) {
        throw Exception("process requires a key name or a KeyInfo", "");
    }
    const Value keycode = GetProperty(ctx, value, "keycode");
    const Value modifier = GetProperty(ctx, value, "modifier");
    return KeyEvent(ToInt32(ctx, keycode.get()), ToInt32(ctx, modifier.get()));
}

const char* ResultName(ProcessResult result) {
    switch (result) {
        case kAccepted:
            return "accepted";
        case kRejected:
            return "rejected";
        default:
            return "noop";
    }
}

JSValue Process(JSContext* ctx,
                JSValueConst self,
                int argc,
                JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "process requires a key");
        }
        const KeyEvent key = ToKeyEvent(ctx, argv[0]);
        return NewString(ctx, ResultName(Self(ctx, self)->ProcessKeyEvent(key)))
            .release();
    });
}

}  // namespace

void RegisterNativeProcessor(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"process", Process, 1},
    };
    DefineClass(ctx, "Processor", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyHandle<Native>);
}

JSValue MakeNativeProcessor(JSContext* ctx,
                            const Classes& classes,
                            Engine* engine,
                            const std::string& name,
                            const std::string& name_space) {
    try {
        auto* component = Processor::Require(name);
        if (!component) {
            throw Exception("unknown processor '" + name + "'", "");
        }
        if (!engine->schema()) {
            throw Exception("the engine has no schema", "");
        }
        Ticket ticket;
        ticket.engine = engine;
        ticket.schema = engine->schema();
        ticket.name_space = name_space;
        ticket.klass = name;
        Native processor(component->Create(ticket));
        if (!processor) {
            throw Exception("cannot create the processor '" + name + "'", "");
        }
        return WrapHandle(ctx, classes.native_processor, std::move(processor),
                          Runtime::From(ctx)->calls().FrameLease(), "processor")
            .release();
    } catch (const std::exception& error) {
        throw Exception(error.what(), "");
    }
}

}  // namespace js
}  // namespace rime
