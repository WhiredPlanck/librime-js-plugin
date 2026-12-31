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
    const bool supplied = lease != nullptr;
    if (!supplied) {
        lease = std::make_shared<Lease>();
    }
    Scope scope;
    scope.kind = kind;
    scope.anchor = anchor;
    scope.stored_lease = std::move(lease);
    scope.revoke_lease = !supplied;
    scope.stored_keep = std::move(keep);
    scope.permissions = permissions;
    scopes_.push_back(std::move(scope));
    return scopes_.back().Lease();
}

void CallStack::PushBorrowed(EntryKind kind,
                             SegmentAnchor anchor,
                             const KeepFunction& keep,
                             const SharedLease& lease,
                             CallPermissions permissions) {
    Scope scope;
    scope.kind = kind;
    scope.anchor = anchor;
    scope.borrowed_lease = &lease;
    scope.borrowed_keep = &keep;
    scope.permissions = permissions;
    scopes_.push_back(std::move(scope));
}

void CallStack::Pop() {
    Scope& scope = scopes_.back();
    if (scope.revoke_lease) {
        scope.stored_lease->Revoke();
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

CallScope::CallScope(CallStack& stack,
                     EntryKind kind,
                     SegmentAnchor anchor,
                     const CallStack::KeepFunction* borrowed_keep,
                     const SharedLease* borrowed_lease,
                     CallPermissions permissions)
    : stack_(stack) {
    if (!borrowed_keep || !borrowed_lease) {
        throw Exception("borrowed call scope needs a keeper and lease", "");
    }
    stack_.PushBorrowed(kind, anchor, *borrowed_keep, *borrowed_lease,
                        permissions);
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
    return LeaseRef(scopes_.back().Lease());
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
    return scopes_.back().Keeper();
}

void CallStack::Keep(const std::shared_ptr<Subscription>& subscription) const {
    if (scopes_.empty() || !scopes_.back().Keeper()) {
        throw Exception(
            "on() must be called while a component is handling a call", "");
    }
    scopes_.back().Keeper()(subscription);
}

}  // namespace js
}  // namespace rime
