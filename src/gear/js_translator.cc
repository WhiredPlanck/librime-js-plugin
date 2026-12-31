#include "gear/js_translator.h"

#include <rime/common.h>
#include <rime/context.h>
#include <rime/engine.h>

#include "bindings/candidate_spec.h"
#include "bindings/segment_view.h"
#include "gear/js_translation.h"
#include "host.h"

namespace rime {
namespace js {

JsTranslator::JsTranslator(const Ticket& ticket, an<Host> host)
    : Translator(ticket),
      GearBase(ticket, std::move(host), EntryKind::translator) {}

an<Translation> JsTranslator::Query(const string& input,
                                    const Segment& segment) {
    if (!ready()) {
        return nullptr;
    }
    Runtime::Access access(runtime());
    JSContext* ctx = access.context();
    try {
        const SegmentAnchor anchor =
            AnchorIn(&engine_->context()->composition(), &segment);
        // The segment argument is read on every candidate the script yields,
        // so the round owns it, not the single handler call.
        const SharedLease round = std::make_shared<Lease>();
        const SharedInput composition_input =
            MakeSharedInput(engine_->context()->input());
        Frame frame(*this, EntryKind::translator, anchor);
        Value input_value = NewString(ctx, input);
        Value segment_value =
            SegmentToView(ctx, host_->classes().segment_view, anchor,
                          LeaseRef(round), composition_input);
        JSValueConst argv[] = {input_value.get(), segment_value.get()};
        Value iterable = CallHandler(runtime()->atoms().translate, 2, argv);
        // An absent handler and a handler that declines both mean the same
        // thing: this translator has nothing to offer.
        if (iterable.empty() || JS_IsNull(iterable.get()) ||
            JS_IsUndefined(iterable.get())) {
            return nullptr;
        }
        const CandidateDefaults defaults{segment.start, segment.end,
                                         identity()};
        an<Translation> translation = New<JsTranslation>(
            host_, std::move(iterable), defaults, identity(), round,
            EntryKind::translator, anchor, Keeper(), composition_input);
        if (translation->exhausted()) {
            return nullptr;
        }
        return translation;
    } catch (const std::exception& error) {
        ReportFailure("translator", error);
        return nullptr;
    }
}

}  // namespace js
}  // namespace rime
