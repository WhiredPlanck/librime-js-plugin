// Behaviour written from the component's specification rather than translated
// from an existing script, to see what the API has to support. A component that
// needs nothing here is one the contract already covers.

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/key_event.h>
#include <rime/menu.h>
#include <rime/engine.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/service.h>
#include <rime/translation.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "commit_history_text.h"
#include "gear/js_filter.h"
#include "gear/js_processor.h"
#include "gear_fixture.h"

namespace rime {
namespace js {
namespace test {
namespace {

std::vector<std::string> Comments(an<Translation> translation) {
    std::vector<std::string> comments;
    for (; translation && !translation->exhausted(); translation->Next()) {
        if (const an<Candidate> candidate = translation->Peek()) {
            comments.push_back(candidate->comment());
        }
    }
    return comments;
}

std::vector<std::string> Texts(an<Translation> translation) {
    std::vector<std::string> texts;
    for (; translation && !translation->exhausted(); translation->Next()) {
        if (const an<Candidate> candidate = translation->Peek()) {
            texts.push_back(candidate->text());
        }
    }
    return texts;
}

std::filesystem::path UserData(const char* file) {
    return std::filesystem::path(Service::instance().deployer().user_data_dir) /
           file;
}

class SpecTest : public GearTest {};

// Spec: while a candidate's displayed reading disagrees with a correction table
// keyed by that reading, show the correction. A candidate the table does not
// name keeps its reading, or loses it when the schema asked for that.
TEST_F(SpecTest, CorrectsTheReadingOfANamedWord) {
    WriteModule("corrections", R"(
        export function create({ engine }) {
            const config = engine.schema.config;
            const keep = config.getBool("translator/keep_comments");
            const table = new Map([
                ["gei yu", "jǐ yǔ"],
                ["mo yang", "mú yàng"],
                ["pu jie", "仆街"],
            ]);
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        // The reading arrives as a display string: the host has
                        // no accessor for a candidate's spelling.
                        const reading = /^［(.*)］$/.exec(candidate.comment);
                        if (!reading) {
                            yield candidate;
                            continue;
                        }
                        const fix = table.get(reading[1].trim().toLowerCase());
                        if (fix !== undefined) {
                            yield candidate.with({ comment: fix });
                        } else if (keep) {
                            yield candidate;
                        } else {
                            yield candidate.with({ comment: "" });
                        }
                    }
                },
            };
        })");
    engine_->schema()->config()->SetItem("translator/keep_comments",
                                         New<ConfigValue>(true));
    JsFilter filter(TicketFor("corrections"), host_);

    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("phrase", 0, 6, "给予", "［gei yu］"));
    source->Append(New<SimpleCandidate>("phrase", 0, 6, "笔记", "［bi ji］"));
    source->Append(New<SimpleCandidate>("phrase", 0, 6, "沉默", ""));
    CandidateList candidates;
    EXPECT_EQ(Comments(filter.Apply(source, &candidates)),
              (std::vector<std::string>{"jǐ yǔ", "［bi ji］", ""}));

    // Without keep_comments the reading shows only where it was corrected.
    engine_->schema()->config()->SetItem("translator/keep_comments",
                                         New<ConfigValue>(false));
    JsFilter quiet(TicketFor("corrections"), host_);
    auto again = New<FifoTranslation>();
    again->Append(New<SimpleCandidate>("phrase", 0, 6, "给予", "［gei yu］"));
    again->Append(New<SimpleCandidate>("phrase", 0, 6, "笔记", "［bi ji］"));
    CandidateList quiet_candidates;
    EXPECT_EQ(Comments(quiet.Apply(again, &quiet_candidates)),
              (std::vector<std::string>{"jǐ yǔ", ""}));
}

// Spec: leave the first n candidates in place, then promote up to count words
// longer than the first, in the order they were offered.
TEST_F(SpecTest, PromotesLongerWordsIntoAPosition) {
    WriteModule("promote", R"(
        export function create({ engine }) {
            const config = engine.schema.config;
            const index = config.getInt("promote/index") ?? 3;
            const count = config.getInt("promote/count") ?? 2;
            const length = (text) => Array.from(text).length;
            return {
                *filter(translation) {
                    const head = [];
                    const promoted = [];
                    const rest = [];
                    let shortest = 0;
                    let seen = 0;
                    for (const candidate of translation) {
                        const chars = length(candidate.text);
                        if (seen === 0) shortest = chars;
                        seen += 1;
                        if (seen <= index) {
                            head.push(candidate);
                        } else if (promoted.length < count && chars > shortest) {
                            promoted.push(candidate);
                        } else {
                            rest.push(candidate);
                        }
                    }
                    yield* head;
                    yield* promoted;
                    yield* rest;
                },
            };
        })");
    JsFilter filter(TicketFor("promote"), host_);

    auto source = New<FifoTranslation>();
    for (const char* text : {"阿", "八", "擦", "啊", "西安", "提案", "词"}) {
        source->Append(New<SimpleCandidate>("abc", 0, 2, text));
    }
    CandidateList candidates;
    EXPECT_EQ(Texts(filter.Apply(source, &candidates)),
              (std::vector<std::string>{"阿", "八", "擦", "西安", "提案", "啊",
                                        "词"}));
}

// Spec: a word the user marks as unwanted stops appearing, and the mark
// survives a restart. Marking is a processor acting on the selection; hiding is
// a filter. Neither needs the host to remember anything.
TEST_F(SpecTest, HidesAMarkedWordAcrossRestarts) {
    // Two words were marked in an earlier session.
    {
        std::ofstream out(UserData("hidden_words.json"));
        out << R"(["le\t了","ni\t你"])";
    }

    WriteModule("hide_words", R"(
        import * as std from "std";
        import { userDataDir } from "rime";

        const STORE = userDataDir + "/hidden_words.json";

        function load() {
            const text = std.loadFile(STORE);
            if (text === null) return new Set();
            try {
                return new Set(JSON.parse(text));
            } catch {
                return new Set();
            }
        }

        function save(words) {
            const file = std.open(STORE, "w");
            if (!file) return false;
            file.puts(JSON.stringify([...words]));
            file.close();
            return true;
        }

        export function create({ engine }) {
            const hidden = load();
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        const code = candidate.preedit || engine.context.input;
                        if (!hidden.has(`${code}\t${candidate.text}`)) {
                            yield candidate;
                        }
                    }
                },
                process(key) {
                    const { context } = engine;
                    if (key.repr !== "Control+d" || key.release ||
                        !context.hasMenu()) {
                        return "noop";
                    }
                    const candidate = context.getSelectedCandidate();
                    if (!candidate) return "noop";
                    const code = candidate.preedit || context.input;
                    hidden.add(`${code}\t${candidate.text}`);
                    return save(hidden) ? "accepted" : "noop";
                },
            };
        })");
    JsFilter filter(TicketFor("hide_words"), host_);

    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("le", 0, 2, "了", "", "le"));
    source->Append(New<SimpleCandidate>("le", 0, 2, "乐", "", "le"));
    source->Append(New<SimpleCandidate>("ni", 0, 2, "你", "", "ni"));
    CandidateList candidates;
    EXPECT_EQ(Texts(filter.Apply(source, &candidates)),
              (std::vector<std::string>{"乐"}));

    // Marking the selected "乐" under the code "le" writes it to the same file.
    JsProcessor processor(TicketFor("hide_words"), host_);
    Context* context = engine_->context();
    context->set_input("le");
    Segment segment(0, 2);
    segment.status = Segment::kGuess;
    segment.menu = New<Menu>();
    auto menu_source = New<FifoTranslation>();
    menu_source->Append(New<SimpleCandidate>("le", 0, 2, "乐", "", "le"));
    segment.menu->AddTranslation(menu_source);
    segment.menu->Prepare(1);
    ASSERT_TRUE(context->composition().AddSegment(segment));
    ASSERT_EQ(processor.ProcessKeyEvent(KeyEvent("Control+d")), kAccepted);

    std::ifstream in(UserData("hidden_words.json"));
    std::stringstream buffer;
    buffer << in.rdbuf();
    EXPECT_EQ(buffer.str(), R"(["le\t了","ni\t你","le\t乐"])");

    // A component created now sees the new mark and hides the word.
    JsFilter restarted(TicketFor("hide_words"), host_);
    auto after = New<FifoTranslation>();
    after->Append(New<SimpleCandidate>("le", 0, 2, "了", "", "le"));
    after->Append(New<SimpleCandidate>("le", 0, 2, "乐", "", "le"));
    CandidateList after_candidates;
    EXPECT_TRUE(Texts(restarted.Apply(after, &after_candidates)).empty());

    std::error_code error;
    std::filesystem::remove(UserData("hidden_words.json"), error);
}

// Spec: a key binding is "when the input matches this pattern and the key is
// this one, do these actions". The actions are key sequences fed back to the
// engine, and option changes that keep the highlighted candidate.
//
// Both corpora's key_binder exists for this; stock key_binder matches literal
// key codes only. Everything but the schema shape is ordinary processor work.
TEST_F(SpecTest, RoutesASchemaBindingToAKeySequence) {
    const std::filesystem::path directory =
        std::filesystem::path(Service::instance().deployer().user_data_dir) /
        "js";
    WriteFile(directory / "key_bindings.js", R"(
        export function create({ engine }) {
            const config = engine.schema.config;
            const bindings = [];
            // key_binder/bindings is a list of maps. A map cannot be read as an
            // object, so each entry is read by the keys this component uses.
            const count = config.getListSize("key_binder/bindings");
            for (let at = 0; at < count; at += 1) {
                const path = `key_binder/bindings/@${at}`;
                bindings.push({
                    accept: config.getString(`${path}/accept`),
                    send: config.getString(`${path}/send_sequence`),
                    option: config.getString(`${path}/option`),
                });
            }
            let redirecting = false;
            return {
                process(key) {
                    // A sent key comes back through this processor.
                    if (redirecting || key.release) return "noop";
                    for (const binding of bindings) {
                        if (binding.accept !== key.repr) continue;
                        redirecting = true;
                        try {
                            for (const piece of (binding.send ?? "").split(" ")) {
                                if (piece) engine.processKey(piece);
                            }
                            if (binding.option) {
                                const { context } = engine;
                                context.setOption(
                                    binding.option,
                                    !context.getOption(binding.option),
                                );
                            }
                        } finally {
                            redirecting = false;
                        }
                        return "accepted";
                    }
                    return "noop";
                },
            };
        })");

    // A binding whose sent key another binding would also catch: a sent key
    // must not start a second round of bindings.
    auto bindings = New<ConfigList>();
    auto send = New<ConfigMap>();
    send->Set("accept", New<ConfigValue>("Control+p"));
    send->Set("send_sequence", New<ConfigValue>("b"));
    bindings->Append(send);
    auto chained = New<ConfigMap>();
    chained->Set("accept", New<ConfigValue>("b"));
    chained->Set("send_sequence", New<ConfigValue>("c"));
    bindings->Append(chained);
    auto toggle = New<ConfigMap>();
    toggle->Set("accept", New<ConfigValue>("Control+t"));
    toggle->Set("option", New<ConfigValue>("simplified"));
    bindings->Append(toggle);

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("schema/schema_id", "spec_test"));
    ASSERT_TRUE(config->SetInt("menu/page_size", 5));
    ASSERT_TRUE(config->SetItem("key_binder/bindings", bindings));
    auto processors = New<ConfigList>();
    processors->Append(New<ConfigValue>("js_processor@key_bindings"));
    ASSERT_TRUE(config->SetItem("engine/processors", processors));
    engine_->ApplySchema(engine_->schema());

    // The bound key sends "b" to the engine, which has no other processor, so
    // the character lands in the commit history. The binding on "b" does not
    // fire, because the key came from a binding rather than from the user.
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("Control+p")));
    EXPECT_EQ(engine_->context()->commit_history().latest_text(), "b");
    const std::string history =
        CommitHistoryText(engine_->context()->commit_history());
    EXPECT_EQ(history.find("[c]c"), std::string::npos) << history;

    // The same key from the user does fire it.
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("b")));
    EXPECT_EQ(engine_->context()->commit_history().latest_text(), "c");

    // An option action flips the switch, and the sent key does not re-enter
    // the binding.
    Context* context = engine_->context();
    EXPECT_FALSE(context->get_option("simplified"));
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("Control+t")));
    EXPECT_TRUE(context->get_option("simplified"));
    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("Control+t")));
    EXPECT_FALSE(context->get_option("simplified"));

    // A key no binding names is left alone.
    EXPECT_FALSE(engine_->ProcessKey(KeyEvent("Control+q")));

    std::error_code error;
    std::filesystem::remove(directory / "key_bindings.js", error);
}

// Spec: before the composition is committed, a segment the user confirmed
// should still be re-editable, and the component needs to know where the
// confirmed prefix ends.
TEST_F(SpecTest, MakesAConfirmedSegmentEditableAgain) {
    WriteModule("editable_editor", R"(
        export function create({ engine }) {
            const { context } = engine;
            const atOrPastSelected = (status) =>
                status === "selected" || status === "confirmed";
            return {
                process(key) {
                    if (key.repr !== "space" || key.release) return "noop";

                    // The confirmed boundary: the end of the last segment the
                    // user has accepted. Four lines over `segments`.
                    let confirmed = 0;
                    for (const segment of context.segments) {
                        if (atOrPastSelected(segment.status)) {
                            confirmed = segment.end;
                        }
                    }
                    if (confirmed === 0) return "noop";

                    // rime's own editor only reopens what is merely selected,
                    // so put the confirmed segments back a step.
                    for (const segment of context.segments) {
                        if (segment.status === "confirmed") {
                            segment.setStatus("selected");
                        }
                    }
                    return "accepted";
                },
            };
        })");
    JsProcessor processor(TicketFor("editable_editor"), host_);
    Context* context = engine_->context();

    // Nothing confirmed: the component leaves the composition alone.
    context->set_input("ab");
    ASSERT_TRUE(context->composition().AddSegment(Segment(0, 2)));
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("space")), kNoop);
    EXPECT_EQ(context->composition().back().status, Segment::kVoid);

    // A confirmed prefix becomes selected, and the segment after it stays.
    context->composition().clear();
    Segment confirmed(0, 1);
    confirmed.status = Segment::kConfirmed;
    ASSERT_TRUE(context->composition().AddSegment(confirmed));
    Segment tail(1, 2);
    tail.status = Segment::kGuess;
    context->composition().push_back(tail);
    context->set_input("ab");

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("space")), kAccepted);
    ASSERT_EQ(context->composition().size(), 2U);
    EXPECT_EQ(context->composition()[0].status, Segment::kSelected);
    EXPECT_EQ(context->composition()[1].status, Segment::kGuess);

    // A key the component does not act on leaves everything as it was.
    Segment again(0, 1);
    again.status = Segment::kConfirmed;
    context->composition().clear();
    ASSERT_TRUE(context->composition().AddSegment(again));
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("a")), kNoop);
    EXPECT_EQ(context->composition()[0].status, Segment::kConfirmed);
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
