#pragma once

#include <rime/common.h>
#include <rime/ticket.h>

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
    GearBase(const Ticket& ticket, an<Host> host);
    virtual ~GearBase();

    GearBase(const GearBase&) = delete;
    GearBase& operator=(const GearBase&) = delete;

protected:
    // Marks one handler call: it publishes the entry kind and the segment the
    // call works on, and revokes the call's leases when it ends.
    class Frame {
    public:
        Frame(GearBase& gear, EntryKind kind, SegmentAnchor anchor = {});
        ~Frame();

        Frame(const Frame&) = delete;
        Frame& operator=(const Frame&) = delete;

    private:
        Runtime* runtime_;
    };

    Runtime* runtime() const;
    JSContext* context() const;

    // True when the component loaded and produced a handler object.
    bool ready() const { return !handlers_.empty(); }
    bool HasHandler(const char* name) const;

    // Calls handlers[name]. The caller holds Runtime::Access. An empty value
    // means the handler is absent.
    Value CallHandler(const char* name, int argc, JSValueConst* argv);

    // The identity derived from the ticket's specifier, which names the config
    // section and defaults each candidate's type.
    const std::string& identity() const { return identity_; }

    an<Host> host_;

private:
    void Load(const Ticket& ticket);
    void Dispose();
    void Keep(std::shared_ptr<Subscription> subscription);

    std::string name_;
    std::string identity_;
    // Handed to every wrapper the component sees, so a handle kept past the
    // component's life is refused instead of pointing at a dead engine.
    SharedLease component_lease_ = std::make_shared<Lease>();
    Value handlers_;
    std::vector<std::shared_ptr<Subscription>> subscriptions_;
};

}  // namespace js
}  // namespace rime
