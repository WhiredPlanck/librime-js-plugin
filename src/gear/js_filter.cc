#include "gear/js_filter.h"

#include <rime/candidate.h>
#include <rime/common.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/engine.h>
#include <rime/schema.h>
#include <rime/segmentation.h>

#include <algorithm>

#include "bindings/candidate_spec.h"
#include "bindings/segment_view.h"
#include "gear/js_translation.h"
#include "gear/js_translation_source.h"
#include "host.h"

namespace rime {
namespace js {
namespace {

// Candidates produced by a filter belong to the segment the translation came
// from; take it from the candidates the script is looking at.
CandidateDefaults DefaultsFrom(const an<Translation>& translation,
                               const std::string& identity) {
    if (const an<Candidate> first = translation->Peek()) {
        return {first->start(), first->end(), identity};
    }
    return {0, 0, identity};
}

// The tags a filter is limited to, read once from "<config namespace>/tags"
// in the schema. rime has the same logic in TagMatching, but does not export it
// from a shared library, so a plugin that has to resolve it through rime.dll on
// Windows carries its own copy.
std::vector<std::string> TagsFromSchema(const Ticket& ticket,
                                        const std::string& config_namespace) {
    std::vector<std::string> tags;
    if (!ticket.schema) {
        return tags;
    }
    if (an<ConfigList> list =
            ticket.schema->config()->GetList(config_namespace + "/tags")) {
        // size() and GetAt() are exported; begin()/end() are not, so the list
        // is walked by index.
        tags.reserve(list->size());
        for (size_t i = 0; i < list->size(); ++i) {
            if (an<ConfigValue> value = As<ConfigValue>(list->GetAt(i))) {
                tags.push_back(value->str());
            }
        }
    }
    return tags;
}

}  // namespace

JsFilter::JsFilter(const Ticket& ticket, an<Host> host)
    : Filter(ticket),
      GearBase(ticket, std::move(host), EntryKind::filter),
      tags_(TagsFromSchema(ticket, config_namespace())) {}

bool JsFilter::TagsMatch(Segment* segment) const {
    if (!segment) {
        return false;
    }
    if (tags_.empty()) {
        // No list, so nothing to be limited to.
        return true;
    }
    return std::any_of(
        tags_.begin(), tags_.end(),
        [segment](const std::string& tag) { return segment->HasTag(tag); });
}

an<Translation> JsFilter::Apply(an<Translation> translation,
                                CandidateList* /*candidates*/) {
    if (!ready()) {
        return translation;
    }
    Runtime::Access access(runtime());
    JSContext* ctx = access.context();
    const Classes& classes = host_->classes();
    // Views handed to the script stay valid as long as the translation that
    // consumes its answer, so the round owns them, not the call.
    const SharedLease round = std::make_shared<Lease>();
    auto tee = std::make_shared<Tee>();
    tee->upstream = translation;
    tee->input = MakeSharedInput(engine_->context()->input());
    try {
        // Read the segment the candidates belong to before the script may have
        // consumed the translation.
        const CandidateDefaults defaults =
            DefaultsFrom(translation, identity());

        Frame frame(*this, EntryKind::filter, anchor_);
        Value source(
            ctx, MakeTranslationIterable(ctx, classes, tee, LeaseRef(round)));
        JSValueConst argv[] = {source.get()};
        Value iterable = CallHandler(runtime()->atoms().filter, 1, argv);
        if (iterable.empty() || JS_IsNull(iterable.get()) ||
            JS_IsUndefined(iterable.get())) {
            round->Revoke();
            return MakeTeeTranslation(std::move(tee));
        }
        return New<JsTranslation>(host_, std::move(iterable), defaults,
                                  identity(), round, EntryKind::filter, anchor_,
                                  Keeper(), tee->input, tee);
    } catch (const std::exception& error) {
        ReportFailure("filter", error);
        round->Revoke();
        return MakeTeeTranslation(std::move(tee));
    }
}

bool JsFilter::AppliesToSegment(Segment* segment) {
    anchor_ = AnchorIn(&engine_->context()->composition(), segment);
    if (!ready()) {
        return TagsMatch(segment);
    }
    Runtime::Access access(runtime());
    const Atoms& atoms = runtime()->atoms();
    if (!HasHandler(atoms.tags_match)) {
        return TagsMatch(segment);
    }
    JSContext* ctx = access.context();
    try {
        Frame frame(*this, EntryKind::filter, anchor_);
        Value segment_value =
            SegmentToView(ctx, host_->classes().segment_view, anchor_,
                          runtime()->calls().FrameLease(),
                          MakeSharedInput(engine_->context()->input()));
        JSValueConst argv[] = {segment_value.get()};
        Value result = CallHandler(atoms.tags_match, 1, argv);
        return ToBool(ctx, result.get());
    } catch (const std::exception& error) {
        ReportFailure("tagsMatch of", error);
        return false;
    }
}

}  // namespace js
}  // namespace rime
