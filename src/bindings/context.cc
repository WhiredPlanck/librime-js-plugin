#include "bindings/rime_module.h"

#include <rime/candidate.h>
#include <rime/composition.h>
#include <rime/commit_history.h>
#include <rime/context.h>
#include <rime/engine.h>
#include <rime/key_event.h>
#include <rime/menu.h>

#include <boost/signals2/connection.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "bindings/candidate_spec.h"
#include "bindings/composition_view.h"
#include "bindings/handle.h"
#include "bindings/input_spec.h"
#include "bindings/offsets.h"
#include "bindings/segment_view.h"
#include "lib/js/call.h"
#include "lib/js/runtime.h"
#include "lib/js/class.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

using SubscriptionRef = std::shared_ptr<Subscription>;

// Boost.Signals2 runs grouped slots before ungrouped ones. Rime connects its
// own handlers ungrouped, so group 0 puts "before" subscriptions ahead of
// them, while "after" stays ungrouped and keeps its place after Rime.
constexpr int kBeforeRimeGroup = 0;

// What a context wrapper carries besides the engine: the runtime that owns it,
// so a member can ask which entry point is running.
struct ContextState {
    Engine* engine;
    Runtime* runtime;
};

ContextState SelfState(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<ContextState>(ctx, this_value, Bindings(ctx).context,
                                      "context");
}

Context* Self(JSContext* ctx, JSValueConst this_value) {
    return SelfState(ctx, this_value).engine->context();
}

void RequireProcessor(JSContext* ctx,
                      JSValueConst this_value,
                      const char* member) {
    if (SelfState(ctx, this_value).runtime->calls().kind() !=
        EntryKind::processor) {
        throw Exception(
            std::string(member) + " is only available to a processor", "");
    }
}

// Unlike the other processor-only edits, rewriting the input after Rime has
// handled a selection is a safe composition boundary.
void RequireInputEditor(JSContext* ctx,
                        JSValueConst this_value,
                        const char* member) {
    const CallStack& calls = SelfState(ctx, this_value).runtime->calls();
    if (calls.kind() != EntryKind::processor && !calls.CanSetInput()) {
        throw Exception(std::string(member) +
                            " is only available to a processor or an "
                            "after-select callback",
                        "");
    }
}

// A refresh starts a new composition round, so it belongs at a boundary where
// rime is not already walking the current one. An after option or property
// callback is such a boundary; the before phase still has the old component
// conditions, and a translator, filter or segmentor is mid-round.
void RequireRecomposer(JSContext* ctx,
                       JSValueConst this_value,
                       const char* member) {
    const CallStack& calls = SelfState(ctx, this_value).runtime->calls();
    if (calls.kind() != EntryKind::processor && !calls.CanRecompose()) {
        throw Exception(
            std::string(member) +
                " is only available to a processor or an after option/property "
                "callback",
            "");
    }
}

size_t IndexArg(JSContext* ctx, JSValueConst value) {
    const int32_t index = ToInt32(ctx, value);
    return index < 0 ? 0 : static_cast<size_t>(index);
}

size_t OptionalCountArg(JSContext* ctx, int argc, JSValueConst* argv) {
    return argc > 0 ? IndexArg(ctx, argv[0]) : 1;
}

// Context::DeleteCandidate() reads the candidate at the index without checking
// that one exists, which is not safe for a segment no translator has answered
// for yet. Answer false before it gets there.
//
// Menu::GetCandidateAt is not exported by the shared library on Windows, so
// prepare up to the index instead of reading it; Prepare is what GetCandidateAt
// would call anyway.
bool CanDelete(Context* context, size_t index) {
    const Composition& composition = context->composition();
    if (composition.empty() || !composition.back().menu || index > 999) {
        return false;
    }
    return composition.back().menu->Prepare(index + 1) > index;
}

JSValue ReadInput(JSContext* ctx,
                  JSValueConst self,
                  int /*argc*/,
                  JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        return NewString(ctx, Self(ctx, self)->input()).release();
    });
}

JSValue ReadCaretPos(JSContext* ctx,
                     JSValueConst self,
                     int /*argc*/,
                     JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        Context* context = Self(ctx, self);
        return NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                                  context->input(), context->caret_pos())))
            .release();
    });
}

JSValue ReadConfirmedPos(JSContext* ctx,
                         JSValueConst self,
                         int /*argc*/,
                         JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        // Exported on Segmentation, so this is rime's own rule: the end of the
        // last segment the user has accepted, zero when there is none.
        Context* context = Self(ctx, self);
        return NewNumber(ctx,
                         static_cast<double>(Utf8ToJsIndex(
                             context->input(),
                             context->composition().GetConfirmedPosition())))
            .release();
    });
}

JSValue ReadSegment(JSContext* ctx,
                    JSValueConst self,
                    int /*argc*/,
                    JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        Runtime* runtime = SelfState(ctx, self).runtime;
        if (const SegmentAnchor anchor = runtime->calls().CurrentSegment()) {
            return SegmentToView(ctx, Bindings(ctx).segment_view, anchor,
                                 runtime->calls().FrameLease(),
                                 MakeSharedInput(Self(ctx, self)->input()))
                .release();
        }
        Segmentation& composition = Self(ctx, self)->composition();
        if (composition.empty()) {
            return JS_NULL;
        }
        const SegmentAnchor anchor{&composition, composition.size() - 1,
                                   nullptr};
        return SegmentToView(ctx, Bindings(ctx).segment_view, anchor,
                             LeaseRef(), MakeSharedInput(composition.input()))
            .release();
    });
}

JSValue ReadSegments(JSContext* ctx,
                     JSValueConst self,
                     int /*argc*/,
                     JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        Runtime* runtime = SelfState(ctx, self).runtime;
        return SegmentsToArray(ctx, Bindings(ctx),
                               Self(ctx, self)->composition(),
                               runtime->calls().FrameLease(),
                               MakeSharedInput(Self(ctx, self)->input()))
            .release();
    });
}

JSValue ReadComposition(JSContext* ctx,
                        JSValueConst self,
                        int /*argc*/,
                        JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        Runtime* runtime = SelfState(ctx, self).runtime;
        return MakeCompositionView(ctx, Bindings(ctx),
                                   &Self(ctx, self)->composition(),
                                   runtime->calls().FrameLease())
            .release();
    });
}

JSValue ReadCommitHistory(JSContext* ctx,
                          JSValueConst self,
                          int /*argc*/,
                          JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        Value result = NewArray(ctx);
        uint32_t index = 0;
        for (const CommitRecord& record : Self(ctx, self)->commit_history()) {
            Value entry = NewObject(ctx);
            SetProperty(ctx, entry.get(), "type",
                        NewString(ctx, record.type).get());
            SetProperty(ctx, entry.get(), "text",
                        NewString(ctx, record.text).get());
            SetElement(ctx, result.get(), index++, entry.get());
        }
        return result.release();
    });
}

JSValue ReadOptions(JSContext* ctx,
                    JSValueConst self,
                    int /*argc*/,
                    JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        Value result = NewObject(ctx);
        for (const auto& [name, value] : Self(ctx, self)->options()) {
            SetProperty(ctx, result.get(), name.c_str(),
                        NewBool(ctx, value).get());
        }
        return result.release();
    });
}

JSValue ReadProperties(JSContext* ctx,
                       JSValueConst self,
                       int /*argc*/,
                       JSValueConst* /*argv*/) {
    return Guard(ctx, [&] {
        Value result = NewObject(ctx);
        for (const auto& [name, value] : Self(ctx, self)->properties()) {
            SetProperty(ctx, result.get(), name.c_str(),
                        NewString(ctx, value).get());
        }
        return result.release();
    });
}

JSValue Commit(JSContext* ctx, JSValueConst self, int, JSValueConst*) noexcept {
    return Guard(ctx,
                 [&] { return JS_NewBool(ctx, Self(ctx, self)->Commit()); });
}

JSValue GetCommitText(JSContext* ctx,
                      JSValueConst self,
                      int,
                      JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        return NewString(ctx, Self(ctx, self)->GetCommitText()).release();
    });
}

JSValue GetScriptText(JSContext* ctx,
                      JSValueConst self,
                      int,
                      JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        return NewString(ctx, Self(ctx, self)->GetScriptText()).release();
    });
}

JSValue GetPreedit(JSContext* ctx,
                   JSValueConst self,
                   int,
                   JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        const Preedit preedit = Self(ctx, self)->GetPreedit();
        Value object = NewObject(ctx);
        SetProperty(ctx, object.get(), "text",
                    NewString(ctx, preedit.text).get());
        SetProperty(ctx, object.get(), "caretPos",
                    NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                                       preedit.text, preedit.caret_pos)))
                        .get());
        SetProperty(ctx, object.get(), "selStart",
                    NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                                       preedit.text, preedit.sel_start)))
                        .get());
        SetProperty(ctx, object.get(), "selEnd",
                    NewNumber(ctx, static_cast<double>(Utf8ToJsIndex(
                                       preedit.text, preedit.sel_end)))
                        .get());
        return object.release();
    });
}

JSValue GetCandidatePreview(JSContext* ctx,
                            JSValueConst self,
                            int,
                            JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        const Composition::CandidatePreview preview =
            Self(ctx, self)->GetCandidatePreview();
        Value object = NewObject(ctx);
        SetProperty(ctx, object.get(), "textBeforeSelection",
                    NewString(ctx, preview.text_before_selection).get());
        SetProperty(ctx, object.get(), "selectedText",
                    NewString(ctx, preview.selected_text).get());
        SetProperty(ctx, object.get(), "textAfterSelection",
                    NewString(ctx, preview.text_after_selection).get());
        return object.release();
    });
}

JSValue IsComposing(JSContext* ctx,
                    JSValueConst self,
                    int,
                    JSValueConst*) noexcept {
    return Guard(
        ctx, [&] { return JS_NewBool(ctx, Self(ctx, self)->IsComposing()); });
}

JSValue HasMenu(JSContext* ctx,
                JSValueConst self,
                int,
                JSValueConst*) noexcept {
    return Guard(ctx,
                 [&] { return JS_NewBool(ctx, Self(ctx, self)->HasMenu()); });
}

JSValue GetSelectedCandidate(JSContext* ctx,
                             JSValueConst self,
                             int,
                             JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        const an<Candidate> candidate = Self(ctx, self)->GetSelectedCandidate();
        if (!candidate) {
            return JS_NULL;
        }
        return CandidateToValue(ctx, candidate, Self(ctx, self)->input())
            .release();
    });
}

JSValue PushInput(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "pushInput requires text");
        }
        return JS_NewBool(ctx,
                          Self(ctx, self)->PushInput(ToString(ctx, argv[0])));
    });
}

JSValue PopInput(JSContext* ctx,
                 JSValueConst self,
                 int argc,
                 JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        return JS_NewBool(
            ctx, Self(ctx, self)->PopInput(OptionalCountArg(ctx, argc, argv)));
    });
}

JSValue DeleteInput(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        return JS_NewBool(ctx, Self(ctx, self)->DeleteInput(
                                   OptionalCountArg(ctx, argc, argv)));
    });
}

JSValue Clear(JSContext* ctx, JSValueConst self, int, JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        Self(ctx, self)->Clear();
        return JS_UNDEFINED;
    });
}

JSValue Select(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "select requires an index");
        }
        return JS_NewBool(ctx, Self(ctx, self)->Select(IndexArg(ctx, argv[0])));
    });
}

JSValue Highlight(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "highlight requires an index");
        }
        return JS_NewBool(ctx,
                          Self(ctx, self)->Highlight(IndexArg(ctx, argv[0])));
    });
}

JSValue DeleteCandidate(JSContext* ctx,
                        JSValueConst self,
                        int argc,
                        JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "deleteCandidate requires an index");
        }
        Context* context = Self(ctx, self);
        const size_t index = IndexArg(ctx, argv[0]);
        return JS_NewBool(
            ctx, CanDelete(context, index) && context->DeleteCandidate(index));
    });
}

JSValue ConfirmCurrentSelection(JSContext* ctx,
                                JSValueConst self,
                                int,
                                JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        return JS_NewBool(ctx, Self(ctx, self)->ConfirmCurrentSelection());
    });
}

JSValue DeleteCurrentSelection(JSContext* ctx,
                               JSValueConst self,
                               int,
                               JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        Context* context = Self(ctx, self);
        const Composition& composition = context->composition();
        return JS_NewBool(
            ctx, !composition.empty() &&
                     CanDelete(context, composition.back().selected_index) &&
                     context->DeleteCurrentSelection());
    });
}

JSValue BeginEditing(JSContext* ctx,
                     JSValueConst self,
                     int,
                     JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        Self(ctx, self)->BeginEditing();
        return JS_UNDEFINED;
    });
}

JSValue ClearTransientOptions(JSContext* ctx,
                              JSValueConst self,
                              int,
                              JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        Self(ctx, self)->ClearTransientOptions();
        return JS_UNDEFINED;
    });
}

JSValue RefreshNonConfirmedComposition(JSContext* ctx,
                                       JSValueConst self,
                                       int,
                                       JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        RequireRecomposer(ctx, self, "refreshNonConfirmedComposition");
        return JS_NewBool(ctx,
                          Self(ctx, self)->RefreshNonConfirmedComposition());
    });
}

JSValue ClearNonConfirmedComposition(JSContext* ctx,
                                     JSValueConst self,
                                     int,
                                     JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        RequireRecomposer(ctx, self, "clearNonConfirmedComposition");
        return JS_NewBool(ctx, Self(ctx, self)->ClearNonConfirmedComposition());
    });
}

JSValue SetCaretPos(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        RequireProcessor(ctx, self, "setCaretPos");
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "setCaretPos requires a position");
        }
        Context* context = Self(ctx, self);
        context->set_caret_pos(
            JsToUtf8Index(context->input(), IndexArg(ctx, argv[0])));
        return JS_UNDEFINED;
    });
}

JSValue SetInput(JSContext* ctx,
                 JSValueConst self,
                 int argc,
                 JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        RequireInputEditor(ctx, self, "setInput");
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "setInput requires text");
        }
        Self(ctx, self)->set_input(ToString(ctx, argv[0]));
        return JS_UNDEFINED;
    });
}

JSValue ClearPreviousSegment(JSContext* ctx,
                             JSValueConst self,
                             int,
                             JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        RequireProcessor(ctx, self, "clearPreviousSegment");
        Self(ctx, self)->ClearPreviousSegment();
        return JS_UNDEFINED;
    });
}

JSValue ReopenPreviousSegment(JSContext* ctx,
                              JSValueConst self,
                              int,
                              JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        RequireProcessor(ctx, self, "reopenPreviousSegment");
        return JS_NewBool(ctx, Self(ctx, self)->ReopenPreviousSegment());
    });
}

JSValue ReopenPreviousSelection(JSContext* ctx,
                                JSValueConst self,
                                int,
                                JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        RequireProcessor(ctx, self, "reopenPreviousSelection");
        return JS_NewBool(ctx, Self(ctx, self)->ReopenPreviousSelection());
    });
}

JSValue AbortComposition(JSContext* ctx,
                         JSValueConst self,
                         int,
                         JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        RequireProcessor(ctx, self, "abortComposition");
        Self(ctx, self)->AbortComposition();
        return JS_UNDEFINED;
    });
}

JSValue GetOption(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "getOption requires a name");
        }
        return JS_NewBool(ctx,
                          Self(ctx, self)->get_option(ToString(ctx, argv[0])));
    });
}

JSValue SetOption(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx,
                                     "setOption requires a name and value");
        }
        Self(ctx, self)->set_option(ToString(ctx, argv[0]),
                                    ToBool(ctx, argv[1]));
        return JS_UNDEFINED;
    });
}

JSValue GetProperty(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1) {
            return JS_ThrowTypeError(ctx, "getProperty requires a name");
        }
        return NewString(ctx,
                         Self(ctx, self)->get_property(ToString(ctx, argv[0])))
            .release();
    });
}

JSValue SetProperty(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx,
                                     "setProperty requires a name and value");
        }
        Self(ctx, self)->set_property(ToString(ctx, argv[0]),
                                      ToString(ctx, argv[1]));
        return JS_UNDEFINED;
    });
}

struct PlaceholderRequest {
    std::set<std::string> tags;
    boost::signals2::connection connection;
};

bool ReadShowOnEmptyTags(JSContext* ctx,
                         int argc,
                         JSValueConst* argv,
                         std::set<std::string>* tags) {
    if (argc < 1 || JS_IsUndefined(argv[0])) {
        return true;
    }
    const auto reject = [ctx]() {
        JS_ThrowTypeError(
            ctx, "showOnEmpty tags must be an array of non-empty strings");
        return false;
    };
    if (!JS_IsArray(argv[0])) {
        return reject();
    }
    const Value length = js::GetProperty(ctx, argv[0], "length");
    const int32_t count = ToInt32(ctx, length.get());
    for (int32_t index = 0; index < count; ++index) {
        const Value element =
            js::GetElement(ctx, argv[0], static_cast<uint32_t>(index));
        if (!JS_IsString(element.get())) {
            return reject();
        }
        std::string tag = ToString(ctx, element.get());
        if (tag.empty()) {
            return reject();
        }
        tags->insert(std::move(tag));
    }
    return true;
}

bool CanInsertEmptyPlaceholder(const Composition& composition) {
    if (composition.empty()) {
        return true;
    }
    const Segment& back = composition.back();
    return composition.size() == 1 && back.start == 0 && back.end == 0 &&
           back.HasTag("placeholder");
}

void InsertEmptyPlaceholder(Context* ctx, const std::set<std::string>& tags) {
    if (!ctx || !ctx->input().empty()) {
        return;
    }
    Composition& composition = ctx->composition();
    if (!CanInsertEmptyPlaceholder(composition)) {
        return;
    }
    Segment placeholder(0, 0);
    placeholder.tags.insert("placeholder");
    placeholder.tags.insert(tags.begin(), tags.end());
    composition.AddSegment(std::move(placeholder));
}

JSValue ShowOnEmpty(JSContext* ctx,
                    JSValueConst self,
                    int argc,
                    JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        const CallStack& calls = SelfState(ctx, self).runtime->calls();
        if (calls.kind() != EntryKind::event || !calls.CanShowOnEmpty()) {
            throw Exception(
                "showOnEmpty is only available in a commit callback", "");
        }
        std::set<std::string> tags;
        if (!ReadShowOnEmptyTags(ctx, argc, argv, &tags)) {
            return JS_EXCEPTION;
        }
        Context* context = Self(ctx, self);
        auto request = std::make_shared<PlaceholderRequest>();
        request->tags = std::move(tags);
        request->connection = context->update_notifier().connect(
            kBeforeRimeGroup, [request](Context* ctx) {
                request->connection.disconnect();
                InsertEmptyPlaceholder(ctx, request->tags);
            });
        return JS_UNDEFINED;
    });
}

struct SubscriptionHandle {
    SubscriptionRef subscription;
};

void DestroySubscription(JSRuntime* runtime, JSValue object) {
    delete static_cast<SubscriptionHandle*>(
        JS_GetOpaque(object, Bindings(runtime).subscription));
}

JSValue Off(JSContext* ctx, JSValueConst self, int, JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        static_cast<SubscriptionHandle*>(
            ThisPointer(ctx, self, Bindings(ctx).subscription))
            ->subscription->Off();
        return JS_UNDEFINED;
    });
}

Value MakeSubscription(JSContext* ctx,
                       JSClassID class_id,
                       SubscriptionRef subscription) {
    auto* handle = new SubscriptionHandle{std::move(subscription)};
    JSValue object = WrapNative(ctx, class_id, handle);
    if (JS_IsException(object)) {
        delete handle;
        return Value(ctx, object);
    }
    return Value(ctx, object);
}

enum class EventOrder { before, after };

std::optional<EventOrder> ParseEventOrder(JSContext* ctx,
                                          JSValueConst options) {
    if (JS_IsUndefined(options) || JS_IsNull(options)) {
        return EventOrder::after;
    }
    if (!JS_IsObject(options)) {
        JS_ThrowTypeError(ctx, "on() options must be an object");
        return std::nullopt;
    }
    const Value order = js::GetProperty(ctx, options, "order");
    if (JS_IsException(order.get())) {
        return std::nullopt;
    }
    if (JS_IsUndefined(order.get()) || JS_IsNull(order.get())) {
        return EventOrder::after;
    }
    if (JS_IsString(order.get())) {
        const std::string text = ToString(ctx, order.get());
        if (text == "before") {
            return EventOrder::before;
        }
        if (text == "after") {
            return EventOrder::after;
        }
    }
    JS_ThrowTypeError(ctx, "on() order must be 'before' or 'after'");
    return std::nullopt;
}

CallPermissions PermissionsForEvent(const std::string& event,
                                    EventOrder order) {
    CallPermissions permissions;
    permissions.can_recompose =
        order == EventOrder::after &&
        (event == "optionUpdate" || event == "propertyUpdate");
    permissions.can_set_input = event == "select" && order == EventOrder::after;
    permissions.can_show_on_empty = event == "commit";
    return permissions;
}

// Calls the script's callback from a rime signal, where an exception may not
// escape. `fill` adds the arguments the event carries.
void Dispatch(Runtime* runtime,
              const std::shared_ptr<Value>& callback,
              const std::function<void(JSContext*, std::vector<Value>&)>& fill,
              const std::string& event,
              EventOrder order,
              const CallStack::KeepFunction& keeper) {
    Runtime::Access access(runtime);
    JSContext* ctx = access.context();
    try {
        CallScope scope(runtime->calls(), EntryKind::event, {}, keeper, nullptr,
                        PermissionsForEvent(event, order));
        std::vector<Value> arguments;
        if (fill) {
            fill(ctx, arguments);
        }
        std::vector<JSValueConst> values;
        values.reserve(arguments.size());
        for (const Value& argument : arguments) {
            values.push_back(argument.get());
        }
        Call(ctx, callback->get(), JS_UNDEFINED,
             static_cast<int>(values.size()), values.data());
    } catch (const std::exception& error) {
        LOG(ERROR) << "js: " << event << " callback failed: " << error.what()
                   << ErrorStack(error);
    }
}

template <class Signal, class Slot>
boost::signals2::connection ConnectOrdered(Signal& signal,
                                           EventOrder order,
                                           Slot slot) {
    if (order == EventOrder::before) {
        return signal.connect(kBeforeRimeGroup, std::move(slot));
    }
    return signal.connect(std::move(slot));
}

// Connects a callback for one event name. Events with an argument fill it in
// through `fill`.
boost::signals2::connection Connect(Context* context,
                                    Runtime* runtime,
                                    const std::string& event,
                                    EventOrder order,
                                    const std::shared_ptr<Value>& callback,
                                    const CallStack::KeepFunction& keeper) {
    using boost::signals2::connection;
    auto plain = [runtime, callback, event, order, keeper](Context*) {
        Dispatch(runtime, callback, nullptr, event, order, keeper);
    };
    auto with_name = [runtime, callback, event, order, keeper](
                         Context*, const string& name) {
        Dispatch(
            runtime, callback,
            [&name](JSContext* ctx, std::vector<Value>& arguments) {
                arguments.push_back(NewString(ctx, name));
            },
            event, order, keeper);
    };
    auto with_key = [runtime, callback, event, order, keeper](
                        Context*, const KeyEvent& key) {
        Dispatch(
            runtime, callback,
            [&key](JSContext* ctx, std::vector<Value>& arguments) {
                arguments.push_back(KeyEventToValue(ctx, key));
            },
            event, order, keeper);
    };

    if (event == "commit") {
        return ConnectOrdered(context->commit_notifier(), order, plain);
    }
    if (event == "update") {
        return ConnectOrdered(context->update_notifier(), order, plain);
    }
    if (event == "select") {
        return ConnectOrdered(context->select_notifier(), order, plain);
    }
    if (event == "delete") {
        return ConnectOrdered(context->delete_notifier(), order, plain);
    }
    if (event == "abort") {
        return ConnectOrdered(context->abort_notifier(), order, plain);
    }
    if (event == "optionUpdate") {
        return ConnectOrdered(context->option_update_notifier(), order,
                              with_name);
    }
    if (event == "propertyUpdate") {
        return ConnectOrdered(context->property_update_notifier(), order,
                              with_name);
    }
    if (event == "unhandledKey") {
        return ConnectOrdered(context->unhandled_key_notifier(), order,
                              with_key);
    }
    throw Exception("unknown event '" + event + "'", "");
}

JSValue On(JSContext* ctx,
           JSValueConst self,
           int argc,
           JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(ctx,
                                     "on() requires an event name and a "
                                     "callback");
        }
        if (!JS_IsFunction(ctx, argv[1])) {
            return JS_ThrowTypeError(ctx, "on() requires a callback function");
        }
        const std::optional<EventOrder> order =
            ParseEventOrder(ctx, argc < 3 ? JS_UNDEFINED : argv[2]);
        if (!order) {
            return JS_EXCEPTION;
        }
        Runtime* runtime = SelfState(ctx, self).runtime;
        const CallStack::KeepFunction keeper = runtime->calls().CurrentKeeper();
        if (!keeper) {
            throw Exception(
                "on() must be called while a component is handling a call", "");
        }
        auto callback = std::make_shared<Value>(ctx, JS_DupValue(ctx, argv[1]));
        auto subscription = std::make_shared<Subscription>(
            Connect(Self(ctx, self), runtime, ToString(ctx, argv[0]), *order,
                    callback, keeper),
            callback);
        runtime->calls().Keep(subscription);
        return MakeSubscription(ctx, Bindings(ctx).subscription, subscription)
            .release();
    });
}

}  // namespace

void RegisterSubscription(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"off", Off, 0},
    };
    DefineClass(ctx, "Subscription", class_id, kMethods, 1,
                DestroySubscription);
}

void RegisterContext(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"commit", Commit, 0},
        {"getCommitText", GetCommitText, 0},
        {"getScriptText", GetScriptText, 0},
        {"getPreedit", GetPreedit, 0},
        {"getCandidatePreview", GetCandidatePreview, 0},
        {"isComposing", IsComposing, 0},
        {"hasMenu", HasMenu, 0},
        {"getSelectedCandidate", GetSelectedCandidate, 0},
        {"pushInput", PushInput, 1},
        {"popInput", PopInput, 0},
        {"deleteInput", DeleteInput, 0},
        {"clear", Clear, 0},
        {"select", Select, 1},
        {"highlight", Highlight, 1},
        {"deleteCandidate", DeleteCandidate, 1},
        {"confirmCurrentSelection", ConfirmCurrentSelection, 0},
        {"deleteCurrentSelection", DeleteCurrentSelection, 0},
        {"beginEditing", BeginEditing, 0},
        {"clearTransientOptions", ClearTransientOptions, 0},
        {"refreshNonConfirmedComposition", RefreshNonConfirmedComposition, 0},
        {"clearNonConfirmedComposition", ClearNonConfirmedComposition, 0},
        {"setCaretPos", SetCaretPos, 1},
        {"setInput", SetInput, 1},
        {"clearPreviousSegment", ClearPreviousSegment, 0},
        {"reopenPreviousSegment", ReopenPreviousSegment, 0},
        {"reopenPreviousSelection", ReopenPreviousSelection, 0},
        {"abortComposition", AbortComposition, 0},
        {"getOption", GetOption, 1},
        {"setOption", SetOption, 2},
        {"getProperty", GetProperty, 1},
        {"setProperty", SetProperty, 2},
        {"showOnEmpty", ShowOnEmpty, 1},
        {"on", On, 3},
    };
    DefineClass(ctx, "Context", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]),
                DestroyHandle<ContextState>);
    static const Getter kGetters[] = {
        {"input", ReadInput},
        {"caretPos", ReadCaretPos},
        {"confirmedPos", ReadConfirmedPos},
        {"segment", ReadSegment},
        {"segments", ReadSegments},
        {"composition", ReadComposition},
        {"commitHistory", ReadCommitHistory},
        {"options", ReadOptions},
        {"properties", ReadProperties},
    };
    DefineGetters(ctx, *class_id, kGetters,
                  sizeof(kGetters) / sizeof(kGetters[0]));
}

JSValue MakeContext(JSContext* ctx,
                    const Classes& classes,
                    Engine* engine,
                    Runtime* runtime,
                    LeaseRef lease) {
    if (!engine) {
        return JS_NULL;
    }
    return WrapHandle(ctx, classes.context, ContextState{engine, runtime},
                      std::move(lease), "context")
        .release();
}

}  // namespace js
}  // namespace rime
