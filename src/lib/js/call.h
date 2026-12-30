#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <boost/signals2/connection.hpp>
#include <rime/segmentation.h>

#include "lib/js/lease.h"
#include "lib/js/value.h"

namespace rime {
namespace js {

// Which entry point is running. `setup` is the component's own create() and
// dispose(), where no entry-specific rule applies.
enum class EntryKind {
    setup,
    translator,
    filter,
    segmentor,
    processor,
    event,
};

// Where a segment view can find its segment again, so a write lands on what
// rime holds rather than on a copy.
struct SegmentAnchor {
    Segmentation* segmentation = nullptr;
    size_t index = 0;
    Segment* direct = nullptr;

    explicit operator bool() const {
        return segmentation != nullptr || direct != nullptr;
    }
};

// Locates a segment inside the composition, so a view can find it again after
// the vector has moved. A segment that is not part of it keeps its address.
SegmentAnchor AnchorIn(Segmentation* composition, const Segment* segment);

// A component subscription. The signal stays connected until the script calls
// off() or the component is destroyed, whichever comes first.
class Subscription {
public:
    using Callback = std::shared_ptr<Value>;

    Subscription(boost::signals2::connection connection, Callback callback)
        : connection_(std::move(connection)), callback_(std::move(callback)) {}

    ~Subscription() { connection_.disconnect(); }

    void Off() {
        connection_.disconnect();
        callback_.reset();
    }

    const Callback& callback() const { return callback_; }

private:
    boost::signals2::connection connection_;
    Callback callback_;
};

// What the current entry point may do. A nested call starts with its own
// permissions instead of inheriting the caller's.
struct CallPermissions {
    bool can_recompose = false;
    bool can_set_input = false;
    bool can_show_on_empty = false;
};

// The scopes of the calls in progress. A wrapper created during a call outlives
// it, so it asks here rather than remembering the call it came from.
class CallStack {
public:
    using KeepFunction = std::function<void(std::shared_ptr<Subscription>)>;

    // Publishes one call. A null `lease` creates one that Pop revokes; a
    // supplied lease is borrowed, for a call whose views must outlive it.
    SharedLease Push(EntryKind kind,
                     SegmentAnchor anchor,
                     KeepFunction keep,
                     SharedLease lease = nullptr,
                     CallPermissions permissions = {});
    void Pop();

    EntryKind kind() const;
    LeaseRef FrameLease() const;
    SegmentAnchor CurrentSegment() const;
    bool CanRecompose() const;
    bool CanSetInput() const;
    bool CanShowOnEmpty() const;
    // The subscription keeper for the innermost call, so an event callback can
    // publish a nested context.on() to the component that owns the callback.
    KeepFunction CurrentKeeper() const;
    void Keep(const std::shared_ptr<Subscription>& subscription) const;

private:
    struct Scope {
        EntryKind kind = EntryKind::setup;
        SegmentAnchor anchor;
        SharedLease lease;
        bool owns_lease = true;
        KeepFunction keep;
        CallPermissions permissions;
    };

    std::vector<Scope> scopes_;
};

// Holds one call scope open. A gear uses it per handler call; a translation
// uses it per candidate it pulls, because a generator's body keeps running
// after translate() returned and still works on the same segment.
class CallScope {
public:
    CallScope(CallStack& stack,
              EntryKind kind,
              SegmentAnchor anchor = {},
              CallStack::KeepFunction keep = {},
              SharedLease lease = nullptr,
              CallPermissions permissions = {});
    ~CallScope();

    CallScope(const CallScope&) = delete;
    CallScope& operator=(const CallScope&) = delete;

private:
    CallStack& stack_;
};

}  // namespace js
}  // namespace rime
