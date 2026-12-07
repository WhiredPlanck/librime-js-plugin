#include "gear/gear_base.h"

#include <rime/common.h>

#include "bindings/rime_module.h"
#include "host.h"

namespace rime {
namespace js {

namespace {

// Every handler name the host may look for, across the four gears. A name the
// script leaves out is normal: the gear then uses its own behaviour. Listing
// the ones it does provide makes a typo visible, because a misspelled handler
// is indistinguishable from an omitted one at call time.
constexpr const char* kHandlerNames[] = {"translate", "filter",  "tagsMatch",
                                         "process",   "segment", "dispose"};

void LogHandlers(JSContext* ctx,
                 JSAtom dispose_atom,
                 const std::string& component_name,
                 JSValueConst handlers) {
    std::string provided;
    for (const char* name : kHandlerNames) {
        Value handler = GetProperty(ctx, handlers, name);
        if (!JS_IsFunction(ctx, handler.get())) {
            continue;
        }
        if (!provided.empty()) {
            provided += ", ";
        }
        provided += name;
    }
    // Symbol.dispose is the other way to name the teardown handler.
    if (dispose_atom != JS_ATOM_NULL) {
        Value handler = GetProperty(ctx, handlers, dispose_atom);
        if (JS_IsFunction(ctx, handler.get())) {
            if (!provided.empty()) {
                provided += ", ";
            }
            provided += "[Symbol.dispose]";
        }
    }
    if (provided.empty()) {
        LOG(WARNING) << "js: '" << component_name
                     << "' provides no handlers and will do nothing";
        return;
    }
    LOG(INFO) << "js: '" << component_name << "' provides: " << provided;
}

}  // namespace

GearBase::GearBase(const Ticket& ticket, an<Host> host)
    : host_(std::move(host)), component_name_(ticket.name_space) {
    Runtime::Access access(runtime());
    Runtime::ComponentScope scope(runtime(), component_name_);
    try {
        Load(ticket);
    } catch (const Exception& error) {
        LOG(ERROR) << "js: cannot load component '" << component_name_ << "' ("
                   << ticket.klass << "): " << error.what() << error.stack();
        handlers_.Reset();
    }
}

GearBase::~GearBase() {
    Dispose();
}

Runtime* GearBase::runtime() const {
    return host_->runtime();
}

JSContext* GearBase::context() const {
    return runtime()->context();
}

void GearBase::Load(const Ticket& ticket) {
    JSContext* ctx = context();
    const Classes& classes = host_->classes();

    // What a component cannot derive for itself: the engine that owns it, and
    // the name the schema gave it. Everything else hangs off the engine; there
    // are no aliases, so there is one way to reach the context and the schema.
    Value info = NewObject(ctx);
    Value engine(ctx, MakeEngine(ctx, classes, ticket.engine));
    SetProperty(ctx, info.get(), "engine", engine.get());
    SetProperty(ctx, info.get(), "name",
                NewString(ctx, ticket.name_space).get());

    Value namespace_value;
    const auto file = runtime()->Resolve(ticket.name_space);
    if (!file.empty()) {
        namespace_value = runtime()->EvaluateModule(file);
    } else {
        // A name that matches no file may still be an export of rime.js.
        namespace_value = runtime()->GetSharedExport(ticket.name_space);
        if (namespace_value.empty() || JS_IsUndefined(namespace_value.get())) {
            throw Exception(
                "no JavaScript module named '" + ticket.name_space + "'", "");
        }
    }

    Value create = JS_IsFunction(ctx, namespace_value.get())
                       ? Value::Borrow(ctx, namespace_value.get())
                       : GetProperty(ctx, namespace_value.get(), "create");
    if (JS_IsFunction(ctx, create.get())) {
        JSValueConst argument = info.get();
        handlers_ =
            Call(ctx, create.get(), namespace_value.get(), 1, &argument);
    } else {
        handlers_ = std::move(namespace_value);
    }
    if (!JS_IsObject(handlers_.get())) {
        throw Exception("component '" + ticket.name_space +
                            "' did not produce a handler object",
                        "");
    }
    LogHandlers(ctx, runtime()->dispose_atom(), component_name_,
                handlers_.get());
}

void GearBase::Dispose() {
    if (handlers_.empty()) {
        return;
    }
    Runtime::Access access(runtime());
    Runtime::ComponentScope scope(runtime(), component_name_);
    JSContext* ctx = access.context();
    try {
        // A plain dispose() wins; Symbol.dispose is the other accepted name.
        Value dispose = GetProperty(ctx, handlers_.get(), "dispose");
        JSAtom dispose_atom = runtime()->dispose_atom();
        if (!JS_IsFunction(ctx, dispose.get()) &&
            dispose_atom != JS_ATOM_NULL) {
            dispose = GetProperty(ctx, handlers_.get(), dispose_atom);
        }
        if (JS_IsFunction(ctx, dispose.get())) {
            Call(ctx, dispose.get(), handlers_.get(), 0, nullptr);
        }
    } catch (const Exception& error) {
        LOG(ERROR) << "js: dispose of '" << component_name_
                   << "' failed: " << error.what() << error.stack();
    }
    handlers_.Reset();
}

bool GearBase::HasHandler(const char* name) const {
    if (!ready()) {
        return false;
    }
    // Reads a property, so it needs the runtime like any other call; taking it
    // here keeps the check safe to call from anywhere.
    Runtime::Access access(runtime());
    Runtime::ComponentScope scope(runtime(), component_name_);
    Value handler = GetProperty(context(), handlers_.get(), name);
    return JS_IsFunction(context(), handler.get());
}

Value GearBase::CallHandler(const char* name, int argc, JSValueConst* argv) {
    if (!ready()) {
        return {};
    }
    Runtime::ComponentScope scope(runtime(), component_name_);
    JSContext* ctx = context();
    Value handler = GetProperty(ctx, handlers_.get(), name);
    if (!JS_IsFunction(ctx, handler.get())) {
        return {};
    }
    return Call(ctx, handler.get(), handlers_.get(), argc, argv);
}

}  // namespace js
}  // namespace rime
