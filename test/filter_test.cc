// Filters as they are written in practice: rewriting a candidate from the
// composition, showing a reading as the preedit, remembering a choice across
// rounds, and reading a table from the user directory.

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/service.h>
#include <rime/translation.h>

#include <filesystem>
#include <string>
#include <vector>

#include "gear/js_filter.h"
#include "gear_fixture.h"

#ifndef RIME_JS_SAMPLE_DIR
#error "RIME_JS_SAMPLE_DIR must point at the sample directory"
#endif

namespace rime {
namespace js {
namespace test {
namespace {

const std::filesystem::path kSampleDir = RIME_JS_SAMPLE_DIR;

std::vector<std::string> Texts(an<Translation> translation) {
    std::vector<std::string> texts;
    for (; translation && !translation->exhausted(); translation->Next()) {
        if (const an<Candidate> candidate = translation->Peek()) {
            texts.push_back(candidate->text());
        }
    }
    return texts;
}

std::vector<std::string> Comments(an<Translation> translation) {
    std::vector<std::string> comments;
    for (; translation && !translation->exhausted(); translation->Next()) {
        if (const an<Candidate> candidate = translation->Peek()) {
            comments.push_back(candidate->comment());
        }
    }
    return comments;
}

class FilterTest : public GearTest {
protected:
    void SetUp() override {
        GearTest::SetUp();
        host_->runtime()->SetSearchPaths({kSampleDir / "js"});
    }
};

TEST_F(FilterTest, TypedCaseDecidesTheCandidatesCase) {
    JsFilter filter(TicketFor("autocap_filter"), host_);
    Context* context = engine_->context();

    // A title case input titles the word matching it, and leaves a word that
    // does not match the code alone.
    context->set_input("Hello");
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("completion", 0, 5, "hello"));
    source->Append(New<SimpleCandidate>("phrase", 0, 5, "hallo"));
    CandidateList candidates;
    EXPECT_EQ(Texts(filter.Apply(source, &candidates)),
              (std::vector<std::string>{"Hello", "hallo"}));

    // Two capitals at the start shout the word.
    context->set_input("HEllo");
    auto shouted = New<FifoTranslation>();
    shouted->Append(New<SimpleCandidate>("completion", 0, 5, "hello"));
    CandidateList shouted_candidates;
    EXPECT_EQ(Texts(filter.Apply(shouted, &shouted_candidates)),
              (std::vector<std::string>{"HELLO"}));

    // Lower case leaves the dictionaries' spelling alone.
    context->set_input("hello");
    auto plain = New<FifoTranslation>();
    plain->Append(New<SimpleCandidate>("completion", 0, 5, "hello"));
    CandidateList plain_candidates;
    EXPECT_EQ(Texts(filter.Apply(plain, &plain_candidates)),
              (std::vector<std::string>{"hello"}));
}

TEST_F(FilterTest, PreeditShowsTheReading) {
    JsFilter filter(TicketFor("t9_preedit"), host_);
    engine_->context()->set_input("244");

    // A word shows its own text; punctuation shows the comment that names it.
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("completion", 0, 3, "cha", "", "244"));
    source->Append(New<SimpleCandidate>("symbol", 0, 3, "，", "逗号"));
    CandidateList candidates;
    an<Translation> result = filter.Apply(source, &candidates);

    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "cha");
    EXPECT_EQ(result->Peek()->preedit(), "cha");
    ASSERT_TRUE(result->Next());
    EXPECT_EQ(result->Peek()->text(), "，");
    EXPECT_EQ(result->Peek()->preedit(), "逗号");
    EXPECT_FALSE(result->Next());
}

TEST_F(FilterTest, RememberedPreferenceComesBackBehindTheNewFirst) {
    Context* context = engine_->context();
    context->set_option("postpone", true);
    JsFilter filter(TicketFor("postpone"), host_);

    auto run = [&](const std::string& input,
                   const std::vector<std::string>& words) {
        context->set_input(input);
        Segment segment(0, input.length());
        if (!filter.AppliesToSegment(&segment)) {
            return std::vector<std::string>();
        }
        auto source = New<FifoTranslation>();
        for (const auto& word : words) {
            source->Append(
                New<SimpleCandidate>("phrase", 0, input.length(), word));
        }
        CandidateList candidates;
        return Texts(filter.Apply(source, &candidates));
    };

    // The first candidate at each length becomes that length's preference.
    EXPECT_EQ(run("a", {"的", "地", "得"}),
              (std::vector<std::string>{"的", "地", "得"}));
    // When it turns up again at a longer length it goes behind the new first.
    EXPECT_EQ(run("ab", {"地", "得", "的"}),
              (std::vector<std::string>{"地", "的", "得"}));
    // Two preferences go oldest last, so the more recent one leads.
    EXPECT_EQ(run("abc", {"得", "的", "地"}),
              (std::vector<std::string>{"得", "地", "的"}));
}

TEST_F(FilterTest, ActsOnlyAtTheEndAndWhenAsked) {
    Context* context = engine_->context();
    context->set_option("postpone", true);
    JsFilter filter(TicketFor("postpone"), host_);

    context->set_input("ab");
    Segment segment(0, 2);
    context->set_caret_pos(1);
    EXPECT_FALSE(filter.AppliesToSegment(&segment));

    context->set_caret_pos(2);
    EXPECT_TRUE(filter.AppliesToSegment(&segment));

    context->set_option("postpone", false);
    EXPECT_FALSE(filter.AppliesToSegment(&segment));
}

TEST_F(FilterTest, AddsThePartFromTheUserTable) {
    const std::filesystem::path table =
        std::filesystem::path(Service::instance().deployer().user_data_dir) /
        "lua/sbxlm/radicals.txt";
    WriteFile(table, "好\t女\n");

    auto tags = New<ConfigList>();
    tags->Append(New<ConfigValue>("radical"));
    ASSERT_TRUE(
        engine_->schema()->config()->SetItem("reverse_lookup/tags", tags));

    JsFilter filter(TicketFor("radicals"), host_);
    Context* context = engine_->context();
    context->set_input("abc");

    Segment segment(0, 3);
    segment.tags.insert("radical");
    ASSERT_TRUE(filter.AppliesToSegment(&segment));

    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("phrase", 0, 3, "好"));
    source->Append(New<SimpleCandidate>("phrase", 0, 3, "你好", "hao"));
    CandidateList candidates;
    EXPECT_EQ(Comments(filter.Apply(source, &candidates)),
              (std::vector<std::string>{" [女]", "hao"}));

    // A segment without the tag is not this filter's business.
    Segment plain(0, 3);
    EXPECT_FALSE(filter.AppliesToSegment(&plain));

    // A fly-code segment has the code itself, and its repeats, taken out of
    // the comment before the part goes on.
    Segment fly(0, 3);
    fly.tags.insert("radical");
    fly.tags.insert("sbfc");
    ASSERT_TRUE(filter.AppliesToSegment(&fly));
    auto again = New<FifoTranslation>();
    again->Append(New<SimpleCandidate>("phrase", 0, 3, "好", "abc abc def"));
    CandidateList fly_candidates;
    an<Translation> result = filter.Apply(again, &fly_candidates);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->comment(), "def [女]");

    std::error_code error;
    std::filesystem::remove(table, error);
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
