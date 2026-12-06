#pragma once

#include <quickjs.h>

namespace rime {

class Config;
class Context;
class Engine;
class Schema;

namespace js {

// Class ids are scoped to the runtime; there is exactly one per process.
struct Classes {
    JSClassID context = 0;
    JSClassID engine = 0;
    JSClassID schema = 0;
    JSClassID config = 0;
    // The iterable a filter receives, and its iterator.
    JSClassID translation = 0;
    JSClassID translation_iterator = 0;
};

// Registers the native classes and the "rime" module that exports them.
Classes RegisterRimeModule(JSContext* ctx);

// Per-class registration, called by RegisterRimeModule.
void RegisterContext(JSContext* ctx, JSClassID* class_id);
void RegisterConfig(JSContext* ctx, JSClassID* class_id);
void RegisterSchema(JSContext* ctx, JSClassID* class_id);
void RegisterEngine(JSContext* ctx, JSClassID* class_id);

// Builds the JS object for a host-owned instance. Wrappers reachable from it
// (engine.context, schema.config) are created here, so they stay stable for as
// long as the wrapper itself.
JSValue MakeContext(JSContext* ctx, const Classes& classes, Context* context);
JSValue MakeConfig(JSContext* ctx, const Classes& classes, Config* config);
JSValue MakeSchema(JSContext* ctx, const Classes& classes, Schema* schema);
JSValue MakeEngine(JSContext* ctx, const Classes& classes, Engine* engine);

}  // namespace js
}  // namespace rime
