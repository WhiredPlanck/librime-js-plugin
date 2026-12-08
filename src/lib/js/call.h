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
enum class EntryKind { setup, translator, filter, segmentor, processor };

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

// The scopes of the calls in progress. A wrapper created during a call outlives
// it, so it asks here rather than remembering the call it came from.
class CallStack {
public:
    using KeepFunction = std::function<void(std::shared_ptr<Subscription>)>;

    SharedLease Push(EntryKind kind, SegmentAnchor anchor, KeepFunction keep);
    void Pop();

    EntryKind kind() const;
    LeaseRef FrameLease() const;
    SegmentAnchor CurrentSegment() const;
    void Keep(const std::shared_ptr<Subscription>& subscription) const;

private:
    struct Scope {
        EntryKind kind = EntryKind::setup;
        SegmentAnchor anchor;
        SharedLease lease;
        KeepFunction keep;
    };

    std::vector<Scope> scopes_;
};

}  // namespace js
}  // namespace rime
