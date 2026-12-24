#include "gear/gear_base.h"

#include <rime/common.h>
#include <rime/schema.h>

#include <filesystem>
#include <system_error>

#include "bindings/rime_module.h"
#include "host.h"
#include "lib/js/runtime.h"

namespace rime {
namespace js {

namespace {

// Every handler name the host may look for, across the four gears. Listing the
// ones a script does provide makes a typo visible, because a misspelled
// handler is indistinguishable from an omitted one at call time.
constexpr const char* kHandlerNames[] = {"translate", "filter",  "tagsMatch",
                                         "process",   "segment", "dispose"};

void LogHandlers(JSContext* ctx,
                 JSAtom dispose_atom,
                 const std::string& identity,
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
        LOG(WARNING) << "js: '" << identity
                     << "' provides no handlers and will do nothing";
        return;
    }
    LOG(INFO) << "js: '" << identity << "' provides: " << provided;
}

bool EndsWith(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) ==
               0;
}

const char* KindName(EntryKind kind) {
    switch (kind) {
        case EntryKind::translator:
            return "translator";
        case EntryKind::filter:
            return "filter";
        case EntryKind::segmentor:
            return "segmentor";
        case EntryKind::processor:
            return "processor";
        case EntryKind::setup:
            return "setup";
    }
    return "setup";
}

// Wanxiang registers one file as a translator, filter and processor by adding
// *T, *F or *P to the prescription. The suffix says which role this instance
// plays; it is not part of the module name or the config path.
void SplitRole(std::string* name, std::string* role) {
    for (const char* suffix : {"*T", "*F", "*P"}) {
        if (EndsWith(*name, suffix)) {
            *role = suffix + 1;
            name->resize(name->size() - 2);
            break;
        }
    }
}

// The short name a specifier stands for, used for the config section, the
// default candidate type and log labels.
std::string DeriveIdentity(const std::string& specifier) {
    std::string identity = specifier;
    if (identity.rfind("./", 0) == 0) {
        identity.erase(0, 2);
    }
    if (EndsWith(identity, ".js")) {
        identity.resize(identity.size() - 3);
    }
    if (EndsWith(identity, "/index")) {
        identity.resize(identity.size() - 6);
    }
    if (!identity.empty() && identity.front() == '/') {
        identity = std::filesystem::path(identity).filename().string();
    } else if (identity.rfind("../", 0) == 0) {
        identity = std::filesystem::path(identity).filename().string();
    }
    return identity;
}

// Splits a component ticket into the module specifier and the optional
// instance alias. The component factory rewrites rime's ticket into
// klass=module, name_space=alias. A ticket built directly in a test has klass
// empty and carries "module[@alias]" in name_space instead.
void SplitSpecifier(const Ticket& ticket,
                    std::string* module,
                    std::string* alias) {
    if (!ticket.klass.empty()) {
        *module = ticket.klass;
        *alias = ticket.name_space;
        return;
    }
    std::string specifier = ticket.name_space;
    const size_t separator = specifier.find('@');
    *module = specifier.substr(0, separator);
    *alias = separator == std::string::npos ? std::string()
                                            : specifier.substr(separator + 1);
}

}  // namespace

GearBase::Frame::Frame(GearBase& gear,
                       EntryKind kind,
                       SegmentAnchor anchor,
                       SharedLease lease)
    : scope_(gear.runtime()->calls(),
             kind,
             anchor,
             gear.Keeper(),
             std::move(lease)) {}

GearBase::GearBase(const Ticket& ticket, an<Host> host, EntryKind kind)
    : host_(std::move(host)), entry_kind_(kind) {
    std::string alias;
    SplitSpecifier(ticket, &name_, &alias);
    SplitRole(&name_, &role_);

    const std::string schema_id =
        ticket.schema ? ticket.schema->schema_id() : std::string();
    const Runtime::ComponentFile resolved =
        runtime()->ResolveComponent(name_, schema_id);
    module_file_ = resolved.file;
    identity_ = DeriveIdentity(name_);
    if (resolved.scoped) {
        identity_ = schema_id + "/" + identity_;
    }
    // An explicit alias is the rime config namespace; without one the
    // schema-scoped identity is the default, so two schemas do not share a
    // config section by accident.
    namespace_ = alias.empty() ? identity_ : alias;

    Runtime::Access access(runtime());
    Runtime::ComponentScope scope(runtime(), identity_);
    try {
        Load(ticket);
    } catch (const std::exception& error) {
        LOG(ERROR) << "js: cannot load component '" << identity_ << "' ("
                   << ticket.klass << "): " << error.what()
                   << ErrorStack(error);
        // A component that subscribed before it failed has nothing left to
        // answer with, so it stops listening now rather than at teardown.
        ClearSubscriptions();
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

    shared_engine_ = ticket.engine;
    if (shared_engine_) {
        shared_token_ = runtime()->RetainShared(shared_engine_);
    }

    // What a component cannot derive for itself: the engine that owns it, and
    // the name the schema gave it. Everything else hangs off the engine; there
    // are no aliases, so there is one way to reach the context and the schema.
    Value info = NewObject(ctx);
    Value engine(ctx, MakeEngine(ctx, classes, ticket.engine, runtime(),
                                 LeaseRef(component_lease_)));
    SetProperty(ctx, info.get(), "engine", engine.get());
    SetProperty(ctx, info.get(), "name", NewString(ctx, identity_).get());
    SetProperty(ctx, info.get(), "namespace", NewString(ctx, namespace_).get());
    SetProperty(ctx, info.get(), "kind",
                NewString(ctx, KindName(entry_kind_)).get());
    SetProperty(ctx, info.get(), "role",
                role_.empty() ? JS_NULL : NewString(ctx, role_).get());

    Frame frame(*this, EntryKind::setup, {}, component_lease_);
    Value namespace_value;
    if (!module_file_.empty()) {
        namespace_value = runtime()->EvaluateModule(module_file_);
    } else {
        // A name that matches no file may still be an export of rime.js.
        namespace_value = runtime()->GetSharedExport(name_);
        if (namespace_value.empty() || JS_IsUndefined(namespace_value.get())) {
            throw Exception("no JavaScript module named '" + name_ + "'", "");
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
        throw Exception(
            "component '" + identity_ + "' did not produce a handler object",
            "");
    }
    LogHandlers(ctx, runtime()->dispose_atom(), identity_, handlers_.get());
}

void GearBase::Dispose() {
    Runtime::Access access(runtime());
    Runtime::ComponentScope scope(runtime(), identity_);
    JSContext* ctx = access.context();
    if (!handlers_.empty()) {
        try {
            Frame frame(*this, EntryKind::setup, {}, component_lease_);
            // A plain dispose() wins; Symbol.dispose is the other accepted
            // name.
            Value dispose = GetProperty(ctx, handlers_.get(), "dispose");
            JSAtom dispose_atom = runtime()->dispose_atom();
            if (!JS_IsFunction(ctx, dispose.get()) &&
                dispose_atom != JS_ATOM_NULL) {
                dispose = GetProperty(ctx, handlers_.get(), dispose_atom);
            }
            if (JS_IsFunction(ctx, dispose.get())) {
                Call(ctx, dispose.get(), handlers_.get(), 0, nullptr);
            }
        } catch (const std::exception& error) {
            LOG(ERROR) << "js: dispose of '" << identity_
                       << "' failed: " << error.what() << ErrorStack(error);
        }
    }
    // A component that failed to load may still have subscribed from create()
    // before it threw.
    ClearSubscriptions();
    handlers_.Reset();
    component_lease_->Revoke();
    // The dispose handler above still sees engine.shared; only after it has run
    // does this component stop keeping the object alive.
    runtime()->ReleaseShared(shared_engine_, shared_token_);
    shared_token_ = 0;
}

bool GearBase::HasHandler(const char* name) const {
    if (!ready()) {
        return false;
    }
    // Reads a property, so it needs the runtime like any other call; taking it
    // here keeps the check safe to call from anywhere.
    Runtime::Access access(runtime());
    Runtime::ComponentScope scope(runtime(), identity_);
    Value handler = GetProperty(context(), handlers_.get(), name);
    return JS_IsFunction(context(), handler.get());
}

Value GearBase::CallHandler(const char* name, int argc, JSValueConst* argv) {
    if (!ready()) {
        return {};
    }
    Runtime::ComponentScope scope(runtime(), identity_);
    JSContext* ctx = context();
    Value handler = GetProperty(ctx, handlers_.get(), name);
    if (!JS_IsFunction(ctx, handler.get())) {
        return {};
    }
    return Call(ctx, handler.get(), handlers_.get(), argc, argv);
}

void GearBase::ClearSubscriptions() {
    for (const auto& subscription : subscriptions_->list) {
        subscription->Off();
    }
    subscriptions_->list.clear();
}

CallStack::KeepFunction GearBase::Keeper() const {
    auto registry = subscriptions_;
    return [registry](std::shared_ptr<Subscription> subscription) {
        registry->list.push_back(std::move(subscription));
    };
}

void GearBase::ReportFailure(const char* role,
                             const std::exception& error) const {
    LOG(ERROR) << "js: " << role << " '" << identity_
               << "' failed: " << error.what() << ErrorStack(error);
}

}  // namespace js
}  // namespace rime
