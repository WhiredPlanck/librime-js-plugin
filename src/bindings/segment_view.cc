#include "bindings/segment_view.h"

#include <memory>
#include <string>

#include <rime/candidate.h>
#include <rime/menu.h>
#include <rime/segmentation.h>

#include "bindings/candidate_view.h"
#include "bindings/offsets.h"
#include "bindings/rime_module.h"
#include "lib/js/class.h"

namespace rime {
namespace js {
namespace {

struct View {
    SegmentAnchor anchor;
    LeaseRef lease;
    // The composition input the segment's byte offsets refer to.
    SharedInput input;
};

void DestroyView(JSRuntime* runtime, JSValue object) {
    delete static_cast<View*>(
        JS_GetOpaque(object, Bindings(runtime).segment_view));
}

Segment* Live(JSContext* ctx, JSValueConst this_value) {
    auto* view = static_cast<View*>(
        ThisPointer(ctx, this_value, Bindings(ctx).segment_view));
    if (!view->lease.alive()) {
        throw Exception(
            "segment is no longer live; use a segment from this call", "");
    }
    if (view->anchor.segmentation) {
        if (view->anchor.index < view->anchor.segmentation->size()) {
            return &(*view->anchor.segmentation)[view->anchor.index];
        }
        throw Exception("segment is no longer part of the composition", "");
    }
    if (view->anchor.direct) {
        return view->anchor.direct;
    }
    throw Exception("there is no segment in this call", "");
}

const char* StatusName(Segment::Status status) {
    switch (status) {
        case Segment::kVoid:
            return "void";
        case Segment::kGuess:
            return "guess";
        case Segment::kSelected:
            return "selected";
        case Segment::kConfirmed:
            return "confirmed";
    }
    return "void";
}

Segment::Status ParseStatus(JSContext* ctx, JSValueConst value) {
    const std::string name = ToString(ctx, value);
    if (name == "void") {
        return Segment::kVoid;
    }
    if (name == "guess") {
        return Segment::kGuess;
    }
    if (name == "selected") {
        return Segment::kSelected;
    }
    if (name == "confirmed") {
        return Segment::kConfirmed;
    }
    throw Exception(
        "setStatus() takes 'void', 'guess', 'selected' or "
        "'confirmed'",
        "");
}

JSValue ReadStart(JSContext* ctx,
                  JSValueConst this_value,
                  int /*argc*/,
                  JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = static_cast<View*>(
            ThisPointer(ctx, this_value, Bindings(ctx).segment_view));
        const Segment* segment = Live(ctx, this_value);
        return NewNumber(ctx, static_cast<double>(
                                  Utf8ToJsIndex(*view->input, segment->start)))
            .release();
    });
}

JSValue ReadEnd(JSContext* ctx,
                JSValueConst this_value,
                int /*argc*/,
                JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = static_cast<View*>(
            ThisPointer(ctx, this_value, Bindings(ctx).segment_view));
        const Segment* segment = Live(ctx, this_value);
        return NewNumber(ctx, static_cast<double>(
                                  Utf8ToJsIndex(*view->input, segment->end)))
            .release();
    });
}

JSValue ReadLength(JSContext* ctx,
                   JSValueConst this_value,
                   int /*argc*/,
                   JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = static_cast<View*>(
            ThisPointer(ctx, this_value, Bindings(ctx).segment_view));
        const Segment* segment = Live(ctx, this_value);
        return NewNumber(ctx, static_cast<double>(
                                  Utf8ToJsIndex(*view->input, segment->end) -
                                  Utf8ToJsIndex(*view->input, segment->start)))
            .release();
    });
}

JSValue ReadStatus(JSContext* ctx,
                   JSValueConst this_value,
                   int /*argc*/,
                   JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        return NewString(ctx, StatusName(Live(ctx, this_value)->status))
            .release();
    });
}

JSValue ReadSelectedIndex(JSContext* ctx,
                          JSValueConst this_value,
                          int /*argc*/,
                          JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        return NewNumber(ctx, static_cast<double>(
                                  Live(ctx, this_value)->selected_index))
            .release();
    });
}

JSValue ReadSelectedCandidate(JSContext* ctx,
                              JSValueConst this_value,
                              int /*argc*/,
                              JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const View* view = static_cast<View*>(
            ThisPointer(ctx, this_value, Bindings(ctx).segment_view));
        const Segment* segment = Live(ctx, this_value);
        const an<Candidate> candidate =
            SegmentCandidateAt(segment, segment->selected_index);
        if (!candidate) {
            return JS_NULL;
        }
        return CandidateToView(ctx, Bindings(ctx).candidate_view, candidate,
                               view->lease, view->input)
            .release();
    });
}

JSValue GetCandidateAt(JSContext* ctx,
                       JSValueConst this_value,
                       int argc,
                       JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "getCandidateAt() requires an index");
        }
        const View* view = static_cast<View*>(
            ThisPointer(ctx, this_value, Bindings(ctx).segment_view));
        const Segment* segment = Live(ctx, this_value);
        const int32_t index = ToInt32(ctx, argv[0]);
        const an<Candidate> candidate = SegmentCandidateAt(
            segment, index < 0 ? 0 : static_cast<size_t>(index));
        if (!candidate) {
            return JS_NULL;
        }
        return CandidateToView(ctx, Bindings(ctx).candidate_view, candidate,
                               view->lease, view->input)
            .release();
    });
}

JSValue ReadPrompt(JSContext* ctx,
                   JSValueConst this_value,
                   int /*argc*/,
                   JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        return NewString(ctx, Live(ctx, this_value)->prompt).release();
    });
}

JSValue ReadTags(JSContext* ctx,
                 JSValueConst this_value,
                 int /*argc*/,
                 JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        const Segment* segment = Live(ctx, this_value);
        Value result = NewArray(ctx);
        uint32_t index = 0;
        for (const std::string& tag : segment->tags) {
            SetElement(ctx, result.get(), index++, NewString(ctx, tag).get());
        }
        return result.release();
    });
}

JSValue HasTag(JSContext* ctx,
               JSValueConst this_value,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "hasTag() requires a tag");
        }
        const std::string tag = ToString(ctx, argv[0]);
        return NewBool(ctx, Live(ctx, this_value)->HasTag(tag)).release();
    });
}

JSValue AddTag(JSContext* ctx,
               JSValueConst this_value,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "addTag() requires a tag");
        }
        Live(ctx, this_value)->tags.insert(ToString(ctx, argv[0]));
        return JS_UNDEFINED;
    });
}

JSValue RemoveTag(JSContext* ctx,
                  JSValueConst this_value,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "removeTag() requires a tag");
        }
        Live(ctx, this_value)->tags.erase(ToString(ctx, argv[0]));
        return JS_UNDEFINED;
    });
}

JSValue SetPrompt(JSContext* ctx,
                  JSValueConst this_value,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "setPrompt() requires text");
        }
        Live(ctx, this_value)->prompt = ToString(ctx, argv[0]);
        return JS_UNDEFINED;
    });
}

JSValue SetStatus(JSContext* ctx,
                  JSValueConst this_value,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "setStatus() requires a status");
        }
        Live(ctx, this_value)->status = ParseStatus(ctx, argv[0]);
        return JS_UNDEFINED;
    });
}

}  // namespace

// Menu::GetCandidateAt is not exported from a shared rime; prepare the menu
// and read a one-candidate page, as it does internally.
an<Candidate> SegmentCandidateAt(const Segment* segment, size_t index) {
    if (!segment->menu || segment->status == Segment::kVoid || index > 999) {
        return nullptr;
    }
    const an<Menu> menu = segment->menu;
    if (menu->Prepare(index + 1) <= index) {
        return nullptr;
    }
    std::unique_ptr<Page> page(menu->CreatePage(index + 1, 0));
    if (!page || index >= page->candidates.size()) {
        return nullptr;
    }
    return page->candidates[index];
}

Segment* LiveSegment(JSContext* ctx, JSValueConst value) {
    return Live(ctx, value);
}

void RegisterSegmentView(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"hasTag", HasTag, 1},       {"addTag", AddTag, 1},
        {"removeTag", RemoveTag, 1}, {"setPrompt", SetPrompt, 1},
        {"setStatus", SetStatus, 1}, {"getCandidateAt", GetCandidateAt, 1},
    };
    DefineClass(ctx, "SegmentView", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]), DestroyView);

    static const Getter kGetters[] = {
        {"start", ReadStart},
        {"end", ReadEnd},
        {"length", ReadLength},
        {"status", ReadStatus},
        {"selectedIndex", ReadSelectedIndex},
        {"selectedCandidate", ReadSelectedCandidate},
        {"prompt", ReadPrompt},
        {"tags", ReadTags},
    };
    DefineGetters(ctx, *class_id, kGetters,
                  sizeof(kGetters) / sizeof(kGetters[0]));
}

Value SegmentToView(JSContext* ctx,
                    JSClassID class_id,
                    const SegmentAnchor& anchor,
                    LeaseRef lease,
                    SharedInput input) {
    if (!anchor) {
        throw Exception("there is no segment in this call", "");
    }
    auto* view = new View{anchor, std::move(lease), std::move(input)};
    JSValue object = WrapNative(ctx, class_id, view);
    if (JS_IsException(object)) {
        delete view;
        return Value(ctx, object);
    }
    Value result(ctx, object);
    Freeze(ctx, result.get());
    return result;
}

}  // namespace js
}  // namespace rime
