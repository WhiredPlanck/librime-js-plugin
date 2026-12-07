#include "gear/js_translation.h"

#include <rime/common.h>

#include "host.h"

namespace rime {
namespace js {

JsTranslation::JsTranslation(an<Host> host,
                             Value iterable,
                             const CandidateDefaults& defaults,
                             std::string component_name)
    : host_(std::move(host)),
      defaults_(defaults),
      component_name_(std::move(component_name)) {
    Runtime::Access access(host_->runtime());
    iterator_ = std::make_unique<Iterator>(
        access.context(), host_->runtime()->iterator_atom(), iterable.get());
    Next();
}

bool JsTranslation::Next() {
    if (exhausted()) {
        return false;
    }
    Runtime::Access access(host_->runtime());
    Runtime::ComponentScope scope(host_->runtime(), component_name_);
    try {
        Value item;
        if (!iterator_->Next(&item)) {
            set_exhausted(true);
            return false;
        }
        candidate_ =
            CandidateFromValue(access.context(), item.get(), defaults_);
        return true;
    } catch (const Exception& error) {
        LOG(ERROR) << "js: translation error: " << error.what()
                   << error.stack();
        set_exhausted(true);
        return false;
    }
}

an<Candidate> JsTranslation::Peek() {
    return candidate_;
}

}  // namespace js
}  // namespace rime
