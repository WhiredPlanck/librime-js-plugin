#include "gear/quickjs_translator.h"

#include <rime/common.h>

#include "bindings/candidate_spec.h"
#include "bindings/input_spec.h"
#include "gear/js_translation.h"
#include "host.h"

namespace rime {
namespace js {

QuickJSTranslator::QuickJSTranslator(const Ticket& ticket, an<Host> host)
    : Translator(ticket), GearBase(ticket, std::move(host)) {}

an<Translation> QuickJSTranslator::Query(const string& input,
                                         const Segment& segment) {
    if (!ready()) {
        return nullptr;
    }
    Runtime::Access access(runtime());
    JSContext* ctx = access.context();
    try {
        Value input_value = NewString(ctx, input);
        Value segment_value = SegmentToValue(ctx, segment);
        JSValueConst argv[] = {input_value.get(), segment_value.get()};
        Value iterable = CallHandler("translate", 2, argv);
        if (iterable.empty()) {
            return nullptr;
        }
        const CandidateDefaults defaults{segment.start, segment.end,
                                         name_space_};
        an<Translation> translation =
            New<JsTranslation>(host_, std::move(iterable), defaults);
        if (translation->exhausted()) {
            return nullptr;
        }
        return translation;
    } catch (const Exception& error) {
        LOG(ERROR) << "quickjs: translator '" << name_space_
                   << "' failed: " << error.what() << error.stack();
        return nullptr;
    }
}

}  // namespace js
}  // namespace rime
