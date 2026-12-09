// Behaviour written from the component's specification rather than translated
// from an existing script, to see what the API has to support. A component that
// needs nothing here is one the contract already covers.

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/context.h>
#include <rime/key_event.h>
#include <rime/menu.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/service.h>
#include <rime/translation.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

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
    engine_->schema()->config()->SetBool("translator/keep_comments", true);
    JsFilter filter(TicketFor("corrections"), host_);

    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("phrase", 0, 6, "给予", "［gei yu］"));
    source->Append(New<SimpleCandidate>("phrase", 0, 6, "笔记", "［bi ji］"));
    source->Append(New<SimpleCandidate>("phrase", 0, 6, "沉默", ""));
    CandidateList candidates;
    EXPECT_EQ(Comments(filter.Apply(source, &candidates)),
              (std::vector<std::string>{"jǐ yǔ", "［bi ji］", ""}));

    // Without keep_comments the reading shows only where it was corrected.
    engine_->schema()->config()->SetBool("translator/keep_comments", false);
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
                        !context.hasMenu) {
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

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
