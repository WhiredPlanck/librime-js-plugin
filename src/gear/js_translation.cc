#include "gear/js_translation.h"

#include <rime/common.h>

#include "host.h"

namespace rime {
namespace js {

JsTranslation::JsTranslation(an<Host> host,
                             Value iterable,
                             const CandidateDefaults& defaults,
                             std::string identity,
                             SharedLease lease,
                             EntryKind kind,
                             SegmentAnchor anchor,
                             CallStack::KeepFunction keep,
                             SharedInput input,
                             std::shared_ptr<Tee> fallback)
    : host_(std::move(host)),
      defaults_(defaults),
      identity_(std::move(identity)),
      input_(std::move(input)),
      lease_(std::move(lease)),
      kind_(kind),
      anchor_(anchor),
      keep_(std::move(keep)),
      fallback_(std::move(fallback)) {
    Runtime::Access access(host_->runtime());
    iterator_ = std::make_unique<Iterator>(host_->runtime(), iterable.get());
    Next();
}

JsTranslation::~JsTranslation() {
    if (lease_) {
        lease_->Revoke();
    }
}

bool JsTranslation::NextFromScript() {
    Runtime::Access access(host_->runtime());
    Runtime::ComponentScope scope(host_->runtime(), identity_);
    // A generator runs one step per candidate, long after the handler
    // returned; the scope belongs to this translation's lease so the segment
    // it works on stays the same one.
    CallScope call(host_->runtime()->calls(), kind_, anchor_, &keep_, &lease_);
    try {
        Value item;
        if (!iterator_->Next(&item)) {
            return false;
        }
        candidate_ =
            CandidateFromValue(access.context(), item.get(), defaults_,
                               host_->classes().candidate_view, *input_);
        return true;
    } catch (const std::exception& error) {
        LOG(ERROR) << "js: translation error: " << error.what()
                   << ErrorStack(error);
        failed_ = true;
        return false;
    }
}

bool JsTranslation::NextFromFallback() {
    candidate_ = PullFromTee(*fallback_, replay_position_);
    return candidate_ != nullptr;
}

bool JsTranslation::Next() {
    if (exhausted()) {
        return false;
    }
    if (!failed_) {
        if (NextFromScript()) {
            ++served_;
            return true;
        }
        if (!failed_ || !fallback_) {
            candidate_.reset();
            set_exhausted(true);
            return false;
        }
        // The script failed after serving `served_` candidates. Those came
        // from the head of the upstream, so the replay resumes after them.
        replay_position_ = served_;
    }
    if (!NextFromFallback()) {
        candidate_.reset();
        set_exhausted(true);
        return false;
    }
    return true;
}

an<Candidate> JsTranslation::Peek() {
    return candidate_;
}

}  // namespace js
}  // namespace rime
