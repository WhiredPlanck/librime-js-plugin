#include "gear/gear_base.h"

#include <rime/common.h>

#include "bindings/rime_module.h"
#include "host.h"

namespace rime {
namespace js {

GearBase::GearBase(const Ticket& ticket, an<Host> host)
    : host_(std::move(host)), component_name_(ticket.name_space) {
    Runtime::Access access(runtime());
    try {
        Load(ticket);
    } catch (const Exception& error) {
        LOG(ERROR) << "quickjs: cannot load component '" << component_name_
                   << "' (" << ticket.klass << "): " << error.what()
                   << error.stack();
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

    Value env = NewObject(ctx);
    SetProperty(ctx, env.get(), "nameSpace",
                NewString(ctx, ticket.name_space).get());
    Value engine(ctx, MakeEngine(ctx, classes, ticket.engine));
    SetProperty(ctx, env.get(), "engine", engine.get());
    SetProperty(ctx, env.get(), "context",
                GetProperty(ctx, engine.get(), "context").get());
    SetProperty(ctx, env.get(), "schema",
                GetProperty(ctx, engine.get(), "schema").get());

    Value namespace_value;
    const auto file = runtime()->Resolve(ticket.name_space);
    if (!file.empty()) {
        namespace_value = runtime()->EvaluateModule(file);
    } else {
        // A name that matches no file may still be an export of rime.js.
        namespace_value = runtime()->GetLegacyExport(ticket.name_space);
        if (namespace_value.empty() || JS_IsUndefined(namespace_value.get())) {
            throw Exception(
                "no JavaScript module named '" + ticket.name_space + "'", "");
        }
    }

    Value create = JS_IsFunction(ctx, namespace_value.get())
                       ? Value::Borrow(ctx, namespace_value.get())
                       : GetProperty(ctx, namespace_value.get(), "create");
    if (JS_IsFunction(ctx, create.get())) {
        JSValueConst argument = env.get();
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
}

void GearBase::Dispose() {
    if (handlers_.empty()) {
        return;
    }
    Runtime::Access access(runtime());
    JSContext* ctx = access.context();
    try {
        Value dispose = GetProperty(ctx, handlers_.get(), "dispose");
        if (JS_IsFunction(ctx, dispose.get())) {
            Call(ctx, dispose.get(), handlers_.get(), 0, nullptr);
        }
    } catch (const Exception& error) {
        LOG(ERROR) << "quickjs: dispose of '" << component_name_
                   << "' failed: " << error.what() << error.stack();
    }
    handlers_.Reset();
}

bool GearBase::HasHandler(const char* name) const {
    if (!ready()) {
        return false;
    }
    Value handler = GetProperty(context(), handlers_.get(), name);
    return JS_IsFunction(context(), handler.get());
}

Value GearBase::CallHandler(const char* name, int argc, JSValueConst* argv) {
    if (!ready()) {
        return {};
    }
    JSContext* ctx = context();
    Value handler = GetProperty(ctx, handlers_.get(), name);
    if (!JS_IsFunction(ctx, handler.get())) {
        return {};
    }
    return Call(ctx, handler.get(), handlers_.get(), argc, argv);
}

}  // namespace js
}  // namespace rime
