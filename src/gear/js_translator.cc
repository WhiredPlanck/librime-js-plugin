#include "gear/js_translator.h"

#include <rime/common.h>

#include "bindings/candidate_spec.h"
#include "bindings/segment_view.h"
#include "gear/js_translation.h"
#include "host.h"

namespace rime {
namespace js {

JsTranslator::JsTranslator(const Ticket& ticket, an<Host> host)
    : Translator(ticket), GearBase(ticket, std::move(host)) {}

an<Translation> JsTranslator::Query(const string& input,
                                    const Segment& segment) {
    if (!ready()) {
        return nullptr;
    }
    Runtime::Access access(runtime());
    JSContext* ctx = access.context();
    try {
        const SegmentAnchor anchor{nullptr, 0, const_cast<Segment*>(&segment)};
        Frame frame(*this, EntryKind::translator, anchor);
        Value input_value = NewString(ctx, input);
        Value segment_value =
            SegmentToView(ctx, host_->classes().segment_view, anchor,
                          runtime()->calls().FrameLease());
        JSValueConst argv[] = {input_value.get(), segment_value.get()};
        Value iterable = CallHandler("translate", 2, argv);
        // An absent handler and a handler that declines both mean the same
        // thing: this translator has nothing to offer.
        if (iterable.empty() || JS_IsNull(iterable.get()) ||
            JS_IsUndefined(iterable.get())) {
            return nullptr;
        }
        const CandidateDefaults defaults{segment.start, segment.end,
                                         identity()};
        an<Translation> translation = New<JsTranslation>(
            host_, std::move(iterable), defaults, identity(), nullptr);
        if (translation->exhausted()) {
            return nullptr;
        }
        return translation;
    } catch (const Exception& error) {
        LOG(ERROR) << "js: translator '" << identity()
                   << "' failed: " << error.what() << error.stack();
        return nullptr;
    }
}

}  // namespace js
}  // namespace rime
