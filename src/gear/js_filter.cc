#include "gear/js_filter.h"

#include <rime/candidate.h>
#include <rime/common.h>
#include <rime/config.h>
#include <rime/schema.h>
#include <rime/segmentation.h>

#include <algorithm>

#include "bindings/candidate_spec.h"
#include "bindings/input_spec.h"
#include "gear/js_translation.h"
#include "gear/js_translation_source.h"
#include "host.h"

namespace rime {
namespace js {
namespace {

// Candidates produced by a filter belong to the segment the translation came
// from; take it from the candidates the script is looking at.
CandidateDefaults DefaultsFrom(const an<Translation>& translation,
                               const std::string& name_space) {
    if (const an<Candidate> first = translation->Peek()) {
        return {first->start(), first->end(), name_space};
    }
    return {0, 0, name_space};
}

// The tags a filter is limited to, read once from "<name>/tags" in the schema.
// rime has the same logic in TagMatching, but does not export it from a shared
// library, so a plugin that has to resolve it through rime.dll on Windows
// carries its own copy.
std::vector<std::string> TagsFromSchema(const Ticket& ticket) {
    std::vector<std::string> tags;
    if (!ticket.schema) {
        return tags;
    }
    if (an<ConfigList> list =
            ticket.schema->config()->GetList(ticket.name_space + "/tags")) {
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
      GearBase(ticket, std::move(host)),
      tags_(TagsFromSchema(ticket)) {}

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
                                CandidateList* candidates) {
    if (!ready()) {
        return translation;
    }
    Runtime::Access access(runtime());
    JSContext* ctx = access.context();
    try {
        // Read the segment the candidates belong to before the script may have
        // consumed the translation.
        const CandidateDefaults defaults =
            DefaultsFrom(translation, name_space_);

        Value source(
            ctx, MakeTranslationIterable(ctx, host_->classes(), translation));

        Value snapshot = NewArray(ctx);
        for (size_t index = 0; index < candidates->size(); ++index) {
            SetElement(ctx, snapshot.get(), static_cast<uint32_t>(index),
                       CandidateToValue(ctx, (*candidates)[index]).get());
        }

        JSValueConst argv[] = {source.get(), snapshot.get()};
        Value iterable = CallHandler("filter", 2, argv);
        if (iterable.empty()) {
            return translation;
        }
        return New<JsTranslation>(host_, std::move(iterable), defaults,
                                  name_space_);
    } catch (const Exception& error) {
        LOG(ERROR) << "js: filter '" << name_space_
                   << "' failed: " << error.what() << error.stack();
        return translation;
    }
}

bool JsFilter::AppliesToSegment(Segment* segment) {
    if (!ready()) {
        return TagsMatch(segment);
    }
    Runtime::Access access(runtime());
    if (!HasHandler("tagsMatch")) {
        return TagsMatch(segment);
    }
    JSContext* ctx = access.context();
    try {
        Value segment_value = SegmentToValue(ctx, *segment);
        JSValueConst argv[] = {segment_value.get()};
        Value result = CallHandler("tagsMatch", 1, argv);
        return ToBool(ctx, result.get());
    } catch (const Exception& error) {
        LOG(ERROR) << "js: tagsMatch of '" << name_space_
                   << "' failed: " << error.what() << error.stack();
        return false;
    }
}

}  // namespace js
}  // namespace rime
