#include "bindings/rime_module.h"

#include <rime/candidate.h>
#include <rime/composition.h>
#include <rime/context.h>

#include <cstddef>

#include "bindings/candidate_spec.h"
#include "lib/js/class.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

// Set once per registration; see the note on Classes.
JSClassID g_class_id = 0;

Context* Self(JSContext* ctx, JSValueConst this_value) {
    return static_cast<Context*>(ThisPointer(ctx, this_value, g_class_id));
}

size_t IndexArg(JSContext* ctx, JSValueConst value) {
    const int32_t index = ToInt32(ctx, value);
    return index < 0 ? 0 : static_cast<size_t>(index);
}

size_t OptionalCountArg(JSContext* ctx, int argc, JSValueConst* argv) {
    return argc > 0 ? IndexArg(ctx, argv[0]) : 1;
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

JSValue GetPreedit(JSContext* ctx,
                   JSValueConst self,
                   int,
                   JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        const Preedit preedit = Self(ctx, self)->GetPreedit();
        Value object = NewObject(ctx);
        SetProperty(ctx, object.get(), "text",
                    NewString(ctx, preedit.text).get());
        SetProperty(
            ctx, object.get(), "caretPos",
            NewNumber(ctx, static_cast<double>(preedit.caret_pos)).get());
        SetProperty(
            ctx, object.get(), "selStart",
            NewNumber(ctx, static_cast<double>(preedit.sel_start)).get());
        SetProperty(ctx, object.get(), "selEnd",
                    NewNumber(ctx, static_cast<double>(preedit.sel_end)).get());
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
        return CandidateToValue(ctx, candidate).release();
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
        return JS_NewBool(ctx, Self(ctx, self)->DeleteCurrentSelection());
    });
}

JSValue ReopenPreviousSelection(JSContext* ctx,
                                JSValueConst self,
                                int,
                                JSValueConst*) noexcept {
    return Guard(ctx, [&] {
        return JS_NewBool(ctx, Self(ctx, self)->ReopenPreviousSelection());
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

JSValue ContextGetProperty(JSContext* ctx,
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

JSValue ContextSetProperty(JSContext* ctx,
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

}  // namespace

void RegisterContext(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"commit", Commit, 0},
        {"getCommitText", GetCommitText, 0},
        {"getPreedit", GetPreedit, 0},
        {"isComposing", IsComposing, 0},
        {"hasMenu", HasMenu, 0},
        {"getSelectedCandidate", GetSelectedCandidate, 0},
        {"pushInput", PushInput, 1},
        {"popInput", PopInput, 0},
        {"deleteInput", DeleteInput, 0},
        {"clear", Clear, 0},
        {"select", Select, 1},
        {"highlight", Highlight, 1},
        {"confirmCurrentSelection", ConfirmCurrentSelection, 0},
        {"deleteCurrentSelection", DeleteCurrentSelection, 0},
        {"reopenPreviousSelection", ReopenPreviousSelection, 0},
        {"getOption", GetOption, 1},
        {"setOption", SetOption, 2},
        {"getProperty", ContextGetProperty, 1},
        {"setProperty", ContextSetProperty, 2},
    };
    DefineClass(ctx, "Context", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]));
    g_class_id = *class_id;
}

JSValue MakeContext(JSContext* ctx, const Classes& classes, Context* context) {
    if (!context) {
        return JS_NULL;
    }
    Value object(ctx, WrapBorrowed(ctx, classes.context, context));
    CheckResult(ctx, object.get());
    return object.release();
}

}  // namespace js
}  // namespace rime
