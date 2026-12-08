#pragma once

#include <memory>

namespace rime {
namespace js {

// A claim on how long a borrowed handle stays valid. The owner revokes it when
// the call that handed the handle out ends.
class Lease {
public:
    bool alive() const { return alive_; }
    void Revoke() { alive_ = false; }

private:
    bool alive_ = true;
};

using SharedLease = std::shared_ptr<Lease>;

// What a view keeps. A default-constructed reference is unbounded, which is
// how the host's own wrappers outlive any single call.
class LeaseRef {
public:
    LeaseRef() = default;
    explicit LeaseRef(const SharedLease& lease)
        : lease_(lease), bounded_(true) {}

    bool alive() const {
        if (!bounded_) {
            return true;
        }
        const SharedLease lease = lease_.lock();
        return lease && lease->alive();
    }

private:
    std::weak_ptr<Lease> lease_;
    bool bounded_ = false;
};

}  // namespace js
}  // namespace rime
