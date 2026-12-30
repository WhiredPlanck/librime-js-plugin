#include "lib/js/call.h"

namespace rime {
namespace js {

SegmentAnchor AnchorIn(Segmentation* composition, const Segment* segment) {
    if (composition && segment) {
        for (size_t index = 0; index < composition->size(); ++index) {
            if (&(*composition)[index] == segment) {
                return {composition, index, nullptr};
            }
        }
    }
    return {nullptr, 0, const_cast<Segment*>(segment)};
}

SharedLease CallStack::Push(EntryKind kind,
                            SegmentAnchor anchor,
                            KeepFunction keep,
                            SharedLease lease,
                            CallPermissions permissions) {
    const bool borrowed = lease != nullptr;
    if (!borrowed) {
        lease = std::make_shared<Lease>();
    }
    scopes_.push_back(Scope{kind, anchor, std::move(lease), !borrowed,
                            std::move(keep), permissions});
    return scopes_.back().lease;
}

void CallStack::Pop() {
    if (scopes_.back().owns_lease) {
        scopes_.back().lease->Revoke();
    }
    scopes_.pop_back();
}

CallScope::CallScope(CallStack& stack,
                     EntryKind kind,
                     SegmentAnchor anchor,
                     CallStack::KeepFunction keep,
                     SharedLease lease,
                     CallPermissions permissions)
    : stack_(stack) {
    stack_.Push(kind, anchor, std::move(keep), std::move(lease), permissions);
}

CallScope::~CallScope() {
    stack_.Pop();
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

bool CallStack::CanRecompose() const {
    return !scopes_.empty() && scopes_.back().permissions.can_recompose;
}

bool CallStack::CanSetInput() const {
    return !scopes_.empty() && scopes_.back().permissions.can_set_input;
}

bool CallStack::CanShowOnEmpty() const {
    return !scopes_.empty() && scopes_.back().permissions.can_show_on_empty;
}

CallStack::KeepFunction CallStack::CurrentKeeper() const {
    if (scopes_.empty()) {
        return {};
    }
    return scopes_.back().keep;
}

void CallStack::Keep(const std::shared_ptr<Subscription>& subscription) const {
    if (scopes_.empty() || !scopes_.back().keep) {
        throw Exception(
            "on() must be called while a component is handling a call", "");
    }
    scopes_.back().keep(subscription);
}

}  // namespace js
}  // namespace rime
