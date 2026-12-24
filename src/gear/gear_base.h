#pragma once

#include <rime/common.h>
#include <rime/ticket.h>

#include <cstdint>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "lib/js/call.h"
#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

class Host;
class Runtime;

// Loads the component the ticket names and owns its handler object for as long
// as the gear lives. A component that fails to load turns every call into the
// gear's default no-op behaviour instead of breaking the engine.
class GearBase {
public:
    GearBase(const Ticket& ticket, an<Host> host, EntryKind kind);
    virtual ~GearBase();

    GearBase(const GearBase&) = delete;
    GearBase& operator=(const GearBase&) = delete;

protected:
    // Marks one handler call: it publishes the entry kind and the segment the
    // call works on.
    class Frame {
    public:
        Frame(GearBase& gear,
              EntryKind kind,
              SegmentAnchor anchor = {},
              SharedLease lease = nullptr);

        Frame(const Frame&) = delete;
        Frame& operator=(const Frame&) = delete;

    private:
        CallScope scope_;
    };

    Runtime* runtime() const;
    JSContext* context() const;

    // True when the component loaded and produced a handler object.
    bool ready() const { return !handlers_.empty(); }
    bool HasHandler(const char* name) const;

    // Calls handlers[name]. The caller holds Runtime::Access. An empty value
    // means the handler is absent.
    Value CallHandler(const char* name, int argc, JSValueConst* argv);

    // Logs a handler failure with the component that produced it. The role is
    // the gear's name in the message ("processor", "filter", ...).
    void ReportFailure(const char* role, const std::exception& error) const;

    // The identity of the resolved module, derived from the specifier or the
    // schema-scoped path. It names the module, the log label and the default
    // candidate type; an explicit alias names the config section instead.
    const std::string& identity() const { return identity_; }

    // The config section: the explicit alias, or the identity when there is
    // none.
    const std::string& config_namespace() const { return namespace_; }

    // Keeps a subscription alive until the component or the last translation
    // that still carries its registry is gone.
    CallStack::KeepFunction Keeper() const;
    void ClearSubscriptions();

    an<Host> host_;

private:
    void Load(const Ticket& ticket);
    void Dispose();

    // Shared with the translations the component hands out: a generator may
    // still subscribe after the gear has been destroyed.
    struct Subscriptions {
        std::vector<std::shared_ptr<Subscription>> list;
    };

    // The module specifier after the role suffix is removed.
    std::string name_;
    std::string namespace_;
    std::string identity_;
    std::filesystem::path module_file_;
    EntryKind entry_kind_ = EntryKind::setup;
    std::string role_;
    // The engine that owns the component, and the shared object the component
    // keeps alive while it exists.
    Engine* shared_engine_ = nullptr;
    uint64_t shared_token_ = 0;
    // Handed to every wrapper the component sees, so a handle kept past the
    // component's life is refused instead of pointing at a dead engine.
    SharedLease component_lease_ = std::make_shared<Lease>();
    Value handlers_;
    std::shared_ptr<Subscriptions> subscriptions_ =
        std::make_shared<Subscriptions>();
};

}  // namespace js
}  // namespace rime
