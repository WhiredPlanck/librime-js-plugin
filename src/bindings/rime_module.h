#pragma once

#include <quickjs.h>

#include <rime/common.h>

#include "lib/js/lease.h"

namespace rime {

class Config;
class Context;
class Engine;
class Schema;

namespace js {

class Runtime;

// Class ids are scoped to the runtime: a process may host more than one.
struct Classes {
    JSClassID context = 0;
    JSClassID engine = 0;
    JSClassID schema = 0;
    JSClassID config = 0;
    // A YAML config file backed by its own Config object.
    JSClassID config_file = 0;
    // The iterable a filter receives, and its iterator.
    JSClassID translation = 0;
    JSClassID translation_iterator = 0;
    // Live views over the engine's own objects.
    JSClassID candidate_view = 0;
    JSClassID segment_view = 0;
    JSClassID composition_view = 0;
    // What context.on() hands back.
    JSClassID subscription = 0;
    // A reverse lookup dictionary.
    JSClassID reverse = 0;
    // A component-owned key/value store.
    JSClassID store = 0;
    // A component's private data directory.
    JSClassID component_data = 0;
    // A static dictionary.
    JSClassID dictionary = 0;
    // A user dictionary.
    JSClassID user_dictionary = 0;
    // An opaque candidate output that becomes a learnable native Phrase.
    JSClassID learnable_candidate = 0;
    // A compiled text projection.
    JSClassID projection = 0;
    // An OpenCC text converter.
    JSClassID opencc = 0;
    // A built-in processor a script runs itself.
    JSClassID native_processor = 0;
    JSClassID native_translator = 0;
    JSClassID native_translator_iterator = 0;
};

// Registers the native classes and the "rime" module that exports them.
// Fills the caller's table in place, so wrappers may keep a pointer to it.
void RegisterRimeModule(JSContext* ctx, JSAtom iterator_atom, Classes* classes);

// The class ids of the runtime a context belongs to.
const Classes& Bindings(JSContext* ctx);
const Classes& Bindings(JSRuntime* runtime);

// Per-class registration, called by RegisterRimeModule.
void RegisterContext(JSContext* ctx, JSClassID* class_id);
void RegisterConfig(JSContext* ctx, JSClassID* class_id);
void RegisterConfigFile(JSContext* ctx, JSClassID* class_id);
void RegisterSchema(JSContext* ctx, JSClassID* class_id);
void RegisterEngine(JSContext* ctx, JSClassID* class_id);
void RegisterCandidateView(JSContext* ctx, JSClassID* class_id);
void RegisterSegmentView(JSContext* ctx, JSClassID* class_id);
void RegisterCompositionView(JSContext* ctx, JSClassID* class_id);
void RegisterSubscription(JSContext* ctx, JSClassID* class_id);
void RegisterReverse(JSContext* ctx, JSClassID* class_id);
void RegisterStore(JSContext* ctx, JSClassID* class_id);
void RegisterComponentData(JSContext* ctx, JSClassID* class_id);
void RegisterDictionary(JSContext* ctx, JSClassID* class_id);
void RegisterUserDictionary(JSContext* ctx, JSClassID* class_id);
void RegisterProjection(JSContext* ctx, JSClassID* class_id);
void RegisterOpencc(JSContext* ctx, JSClassID* class_id);

// Builds the JS object for a host-owned instance. Wrappers reachable from it
// (engine.context, schema.config) are created here, so they stay stable for as
// long as the wrapper itself.
JSValue MakeContext(JSContext* ctx,
                    const Classes& classes,
                    Engine* engine,
                    Runtime* runtime,
                    LeaseRef lease);
JSValue MakeConfig(JSContext* ctx,
                   const Classes& classes,
                   Config* config,
                   LeaseRef lease);
JSValue MakeOwnedConfig(JSContext* ctx,
                        const Classes& classes,
                        an<Config> config,
                        LeaseRef lease);
JSValue ConfigFileFactory(JSContext* ctx,
                          JSValueConst this_value,
                          int argc,
                          JSValueConst* argv) noexcept;
JSValue MakeSchema(JSContext* ctx,
                   const Classes& classes,
                   Schema* schema,
                   LeaseRef lease);
JSValue SchemaFactory(JSContext* ctx,
                      JSValueConst this_value,
                      int argc,
                      JSValueConst* argv) noexcept;
JSValue MakeEngine(JSContext* ctx,
                   const Classes& classes,
                   Engine* engine,
                   Runtime* runtime,
                   LeaseRef lease);

}  // namespace js
}  // namespace rime
