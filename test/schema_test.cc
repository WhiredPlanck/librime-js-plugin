// A schema, wired the way a user's config wires it: components are named by
// prescription, the plugin finds each file, and the engine composes input
// through processors, segmentors, translators and filters.

#include <gtest/gtest.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/engine.h>
#include <rime/key_event.h>
#include <rime/menu.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/service.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "gear_fixture.h"
#include "log_file.h"

namespace rime {
namespace js {
namespace test {
namespace {

void Append(Config* config,
            const std::string& path,
            const std::vector<std::string>& values) {
    auto list = New<ConfigList>();
    for (const auto& value : values) {
        list->Append(New<ConfigValue>(value));
    }
    config->SetItem(path, list);
}

class SchemaTest : public GearTest {
protected:
    void SetUp() override {
        GearTest::SetUp();

        const auto directory =
            Service::instance().deployer().user_data_dir / "js";
        WriteFile(directory / "schema_segmentor.js", R"(
            export function create() {
                return {
                    segment(segmentation) {
                        const input = segmentation.input;
                        if (!/^[a-z]+$/.test(input)) return;
                        return {
                            segments: [
                                { start: 0, end: input.length, tags: ["abc"] },
                            ],
                        };
                    },
                };
            })");
        WriteFile(directory / "schema_translator.js", R"(
            export function create({ name }) {
                return {
                    *translate(input, segment) {
                        if (!segment.hasTag("abc")) return;
                        yield { text: "第一", comment: name };
                        yield { text: "第二", comment: name };
                    },
                };
            })");
        WriteFile(directory / "schema_extra.js", R"(
            export function create({ engine, name }) {
                return {
                    *translate() {
                        if (!engine.schema.config.getBool(`${name}/enabled`)) return;
                        yield { text: "额外" };
                    },
                };
            })");
        WriteFile(directory / "schema_filter.js", R"(
            export function create({ name }) {
                return {
                    *filter(translation) {
                        for (const candidate of translation) {
                            yield candidate.with({
                                comment: `${name}:${candidate.comment}`,
                            });
                        }
                    },
                };
            })");
        WriteFile(directory / "schema_processor.js", R"(
            export function create({ engine }) {
                return {
                    process(key) {
                        if (key.release || key.ctrl || key.alt) return "noop";
                        if (!/^[a-z]$/.test(key.repr)) return "noop";
                        engine.context.pushInput(key.repr);
                        return "accepted";
                    },
                };
            })");

        Config* config = engine_->schema()->config();
        config->SetString("schema/schema_id", "schema_test");
        config->SetString("schema/name", "schema test");
        config->SetInt("menu/page_size", 5);
        Append(config, "engine/processors",
               {"js_processor@./schema_processor.js"});
        Append(config, "engine/segmentors",
               {"js_segmentor@./schema_segmentor.js"});
        Append(config, "engine/translators",
               {"js_translator@./schema_translator.js",
                "js_translator@*schema_extra"});
        Append(config, "engine/filters", {"js_filter@./schema_filter.js"});
        Append(config, "ice_filter/tags", {"abc"});
        config->SetString("schema_extra/enabled", "true");
        engine_->ApplySchema(engine_->schema());
    }

    void Type(const std::string& input) {
        for (const char key : input) {
            EXPECT_TRUE(engine_->ProcessKey(KeyEvent(std::string(1, key))));
        }
    }

    // Menu::GetCandidateAt is not exported by the shared library on Windows, so
    // take a page instead; CreatePage is exported and prepares as it goes.
    static CandidateList Candidates(Menu* menu, size_t count) {
        std::unique_ptr<Page> page(menu->CreatePage(count, 0));
        return page ? page->candidates : CandidateList();
    }
};

TEST_F(SchemaTest, ComposesThroughEveryComponentType) {
    Type("abc");

    Context* context = engine_->context();
    ASSERT_EQ(context->input(), "abc");
    ASSERT_FALSE(context->composition().empty());
    Segment& segment = context->composition().back();
    EXPECT_TRUE(segment.HasTag("abc"));
    ASSERT_TRUE(segment.menu);

    // The filter ran because the schema gave it the segment's tag, and it
    // knew which section to read that tag from through the component's name.
    const CandidateList candidates = Candidates(segment.menu.get(), 10);
    ASSERT_GE(candidates.size(), 3U);
    std::vector<std::string> texts;
    for (const an<Candidate>& candidate : candidates) {
        texts.push_back(candidate->text());
        EXPECT_EQ(candidate->comment().rfind("schema_filter:", 0), 0U);
    }

    // Both translators contributed: the plain one, and the one named with a
    // leading '*', which resolved and read its config as if it had none.
    EXPECT_NE(std::find(texts.begin(), texts.end(), "额外"), texts.end());
}

TEST_F(SchemaTest, CandidateTypeIsTheComponentName) {
    Type("a");

    Segment& segment = engine_->context()->composition().back();
    ASSERT_TRUE(segment.menu);
    const CandidateList candidates = Candidates(segment.menu.get(), 1);
    ASSERT_GE(candidates.size(), 1U);
    EXPECT_EQ(candidates[0]->type(), "schema_translator");
}

TEST_F(SchemaTest, StarredPrescriptionIsWarnedAbout) {
    EXPECT_TRUE(LogHas("ignoring the '*'"));
}

TEST_F(SchemaTest, SelectingCommitsTheChosenCandidate) {
    Type("ab");

    std::string committed;
    const auto connection = engine_->sink().connect(
        [&committed](const std::string& text) { committed = text; });
    engine_->context()->composition().back().menu->Prepare(10);
    engine_->context()->set_option("_auto_commit", true);

    ASSERT_TRUE(engine_->context()->Select(0));
    connection.disconnect();
    EXPECT_EQ(committed, "第一");
    EXPECT_TRUE(engine_->context()->input().empty());
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
