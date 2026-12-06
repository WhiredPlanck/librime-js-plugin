#pragma once

#include <rime/common.h>
#include <rime/ticket.h>

#include <memory>
#include <string>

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
    Runtime* runtime() const;
    JSContext* context() const;

    // True when the component loaded and produced a handler object.
    bool ready() const { return !handlers_.empty(); }
    bool HasHandler(const char* name) const;

    // Calls handlers[name]. The caller holds Runtime::Access. An empty value
    // means the handler is absent.
    Value CallHandler(const char* name, int argc, JSValueConst* argv);

    // The component's name space, kept separate from the gear classes' own.
    const std::string& component_name() const { return component_name_; }

    an<Host> host_;

private:
    void Load(const Ticket& ticket);
    void Dispose();

    std::string component_name_;
    Value handlers_;
};

}  // namespace js
}  // namespace rime
