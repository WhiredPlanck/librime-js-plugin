#include "lib/js/call.h"

namespace rime {
namespace js {

SharedLease CallStack::Push(EntryKind kind,
                            SegmentAnchor anchor,
                            KeepFunction keep) {
    SharedLease lease = std::make_shared<Lease>();
    scopes_.push_back(Scope{kind, anchor, lease, std::move(keep)});
    return lease;
}

void CallStack::Pop() {
    if (scopes_.empty()) {
        return;
    }
    scopes_.back().lease->Revoke();
    scopes_.pop_back();
}

EntryKind CallStack::kind() const {
    return scopes_.empty() ? EntryKind::setup : scopes_.back().kind;
}

LeaseRef CallStack::FrameLease() const {
    if (scopes_.empty()) {
        return {};
    }
    return LeaseRef(scopes_.back().lease);
}

SegmentAnchor CallStack::CurrentSegment() const {
    if (scopes_.empty()) {
        return {};
    }
    return scopes_.back().anchor;
}

void CallStack::Keep(const std::shared_ptr<Subscription>& subscription) const {
    if (scopes_.empty() || !scopes_.back().keep) {
        throw Exception(
            "on() must be called while a component is handling a "
            "call",
            "");
    }
    scopes_.back().keep(subscription);
}

}  // namespace js
}  // namespace rime
