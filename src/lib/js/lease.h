#pragma once

#include <memory>
#include <utility>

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
// how the host's own wrappers outlive any single call. A bounded reference
// keeps the small lease object alive so checking it does not lock a weak_ptr
// on every property read; the owner still revokes the lease when the call ends.
class LeaseRef {
public:
    LeaseRef() = default;
    explicit LeaseRef(SharedLease lease)
        : lease_(std::move(lease)), bounded_(true) {}

    bool alive() const {
        if (!bounded_) {
            return true;
        }
        return lease_ && lease_->alive();
    }

private:
    SharedLease lease_;
    bool bounded_ = false;
};

}  // namespace js
}  // namespace rime
