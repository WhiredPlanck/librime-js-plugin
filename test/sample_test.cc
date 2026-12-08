// Runs the shipped samples through the real components, so the documentation,
// the samples and the contract cannot drift apart.

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/key_event.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/translation.h>

#include <filesystem>
#include <regex>

#include "gear/js_filter.h"
#include "gear/js_processor.h"
#include "gear/js_segmentor.h"
#include "gear/js_translator.h"
#include "gear_fixture.h"

#ifndef RIME_JS_SAMPLE_DIR
#error "RIME_JS_SAMPLE_DIR must point at the sample directory"
#endif

namespace rime {
namespace js {
namespace test {
namespace {

const std::filesystem::path kSampleDir = RIME_JS_SAMPLE_DIR;

class SampleTest : public GearTest {
protected:
    void SetUp() override {
        GearTest::SetUp();
        host_->runtime()->SetSearchPaths({kSampleDir / "js"});
    }

    // Walks a translation and returns the text of every candidate.
    std::vector<std::string> Texts(an<Translation> translation) {
        std::vector<std::string> texts;
        while (translation && !translation->exhausted()) {
            if (const an<Candidate> candidate = translation->Peek()) {
                texts.push_back(candidate->text());
            }
            translation->Next();
        }
        return texts;
    }
};

TEST_F(SampleTest, DateTranslator) {
    JsTranslator translator(TicketFor("date_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("date", Segment(0, 4)));
    ASSERT_EQ(texts.size(), 2U);
    EXPECT_TRUE(std::regex_match(texts[0], std::regex("\\d{4}-\\d{2}-\\d{2}")))
        << texts[0];
    EXPECT_NE(texts[1].find("年"), std::string::npos) << texts[1];
}

TEST_F(SampleTest, TimeTranslator) {
    JsTranslator translator(TicketFor("time_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("time", Segment(0, 4)));
    ASSERT_EQ(texts.size(), 1U);
    EXPECT_TRUE(std::regex_match(texts[0], std::regex("\\d{2}:\\d{2}:\\d{2}")))
        << texts[0];
}

TEST_F(SampleTest, NumberTranslator) {
    JsTranslator translator(TicketFor("number_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("/123", Segment(0, 4)));
    ASSERT_EQ(texts.size(), 1U);
    EXPECT_EQ(texts[0], "壹佰贰拾叁");
}

TEST_F(SampleTest, UnicodeTranslator) {
    JsTranslator translator(TicketFor("unicode_translator"), host_);

    Segment segment(0, 5);
    segment.tags.insert("unicode");
    const std::vector<std::string> texts =
        Texts(translator.Query("U62fc", segment));
    // The character itself, then the sixteen codes that extend "62fc" by one
    // more hex digit.
    ASSERT_EQ(texts.size(), 17U);
    EXPECT_EQ(texts[0], "拼");
    EXPECT_EQ(texts[1], "\U00062FC0");

    // A segment without the tag is not this translator's business.
    EXPECT_FALSE(translator.Query("U62fc", Segment(0, 5)));

    Segment too_large(0, 7);
    too_large.tags.insert("unicode");
    const std::vector<std::string> rejected =
        Texts(translator.Query("U110000", too_large));
    ASSERT_EQ(rejected.size(), 1U);
    EXPECT_EQ(rejected[0], "数值超限！");
}

TEST_F(SampleTest, EnglishCaseTranslator) {
    JsTranslator translator(TicketFor("english_case_translator"), host_);
    Context* context = engine_->context();

    // Off unless the schema asked for English: "w" belongs to the dictionaries.
    EXPECT_FALSE(translator.Query("w", Segment(0, 1)));

    context->set_option("english", true);
    an<Translation> translation = translator.Query("w", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "w");
    ASSERT_TRUE(translation->Next());
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "W");
    EXPECT_FALSE(translation->Next());

    // The other way round: typing the capital keeps it first.
    an<Translation> upper = translator.Query("W", Segment(0, 1));
    ASSERT_TRUE(upper);
    ASSERT_TRUE(upper->Peek());
    EXPECT_EQ(upper->Peek()->text(), "W");
    ASSERT_TRUE(upper->Next());
    EXPECT_EQ(upper->Peek()->text(), "w");

    // ascii_mode hands the letter to the application, so it offers nothing.
    context->set_option("ascii_mode", true);
    EXPECT_FALSE(translator.Query("w", Segment(0, 1)));

    // Only a single letter; anything longer is a word, not a case question.
    context->set_option("ascii_mode", false);
    EXPECT_FALSE(translator.Query("ww", Segment(0, 2)));
}

TEST_F(SampleTest, CalculatorTranslator) {
    JsTranslator translator(TicketFor("calculator_translator"), host_);
    Segment segment(0, 6);
    segment.tags.insert("calculator");

    const std::vector<std::string> texts =
        Texts(translator.Query("=1+2*3", segment));
    ASSERT_EQ(texts.size(), 2U);
    EXPECT_EQ(texts[0], "7");
    EXPECT_EQ(texts[1], "1+2*3=7");

    // A malformed expression is reported rather than thrown away silently.
    const std::vector<std::string> broken =
        Texts(translator.Query("=1/0", segment));
    ASSERT_EQ(broken.size(), 1U);
    EXPECT_EQ(broken[0], "1/0");

    // Without the tag, the prefix means nothing.
    EXPECT_FALSE(translator.Query("=1+2", Segment(0, 4)));
}

TEST_F(SampleTest, DateSegmentor) {
    JsSegmentor segmentor(TicketFor("date_segmentor"), host_);
    Segmentation segmentation;
    segmentation.Reset("2026-01-31");
    EXPECT_TRUE(segmentor.Proceed(&segmentation));
    ASSERT_EQ(segmentation.size(), 1U);
    EXPECT_EQ(segmentation[0].start, 0U);
    EXPECT_EQ(segmentation[0].end, 10U);
    EXPECT_TRUE(segmentation[0].HasTag("date"));

    Segmentation untouched;
    untouched.Reset("abc");
    EXPECT_TRUE(segmentor.Proceed(&untouched));
    EXPECT_TRUE(untouched.empty());
}

TEST_F(SampleTest, DropShortFilter) {
    JsFilter filter(TicketFor("drop_short_filter"), host_);
    Segment segment(0, 2);
    segment.tags.insert("abc");
    EXPECT_TRUE(filter.AppliesToSegment(&segment));

    CandidateList candidates;
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 2, "a"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "ab", "kept"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "cd"));

    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "ab");
    EXPECT_EQ(result->Peek()->comment(), "kept");

    ASSERT_TRUE(result->Next());
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "cd");
    EXPECT_EQ(result->Peek()->comment(), "筛");

    EXPECT_FALSE(result->Next());
}

TEST_F(SampleTest, LongWordFilter) {
    JsFilter filter(TicketFor("long_word_filter"), host_);

    // The defaults are count 2 and idx 4: the first three candidates stay
    // where they are, and the next two words longer than the first candidate
    // move up to the fourth place.
    CandidateList candidates;
    auto source = New<FifoTranslation>();
    for (const char* text : {"a", "b", "c", "西安", "提案", "词"}) {
        source->Append(New<SimpleCandidate>("abc", 0, 2, text));
    }

    const std::vector<std::string> texts =
        Texts(filter.Apply(source, &candidates));
    EXPECT_EQ(texts,
              (std::vector<std::string>{"a", "b", "c", "西安", "提案", "词"}));

    // Past the first three, a word that is not longer than the first
    // candidate waits until the promoted words have gone by.
    CandidateList held_candidates;
    auto held_source = New<FifoTranslation>();
    for (const char* text : {"阿", "八", "擦", "啊", "西安", "提案"}) {
        held_source->Append(New<SimpleCandidate>("abc", 0, 2, text));
    }
    EXPECT_EQ(
        Texts(filter.Apply(held_source, &held_candidates)),
        (std::vector<std::string>{"阿", "八", "擦", "西安", "提案", "啊"}));
}

TEST_F(SampleTest, SelectKeyCommentFilter) {
    engine_->schema()->set_select_keys("12345");

    JsFilter filter(TicketFor("select_key_comment_filter"), host_);
    Segment segment(0, 2);
    segment.tags.insert("abc");
    EXPECT_TRUE(filter.AppliesToSegment(&segment));

    CandidateList candidates;
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 2, "a"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "b", "kept"));
    source->Append(New<SimpleCandidate>("abc", 0, 2, "c"));

    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->comment(), "1");

    ASSERT_TRUE(result->Next());
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->comment(), "2 kept");

    ASSERT_TRUE(result->Next());
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->comment(), "3");

    EXPECT_FALSE(result->Next());
}

TEST_F(SampleTest, PinCandFilter) {
    const auto type = [this](const std::string& text) {
        engine_->context()->composition().Reset(text);
    };

    auto list = New<ConfigList>();
    list->Append(New<ConfigValue>("le\t了 啦"));
    list->Append(New<ConfigValue>("ni hao\t你好"));
    ASSERT_TRUE(engine_->schema()->config()->SetItem("pin_cand_filter", list));

    JsFilter filter(TicketFor("pin_cand_filter"), host_);
    CandidateList candidates;
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("le", 0, 2, "乐", "", "le"));
    source->Append(New<SimpleCandidate>("le", 0, 2, "了", "", "le"));
    source->Append(New<SimpleCandidate>("le", 0, 2, "啦", "", "le"));
    type("le");
    EXPECT_EQ(Texts(filter.Apply(source, &candidates)),
              (std::vector<std::string>{"了", "啦", "乐"}));

    // "ni hao" also matches the short form "nih".
    CandidateList short_candidates;
    auto short_source = New<FifoTranslation>();
    short_source->Append(New<SimpleCandidate>("nih", 0, 3, "你", "", "nih"));
    short_source->Append(New<SimpleCandidate>("nih", 0, 3, "你好", "", "nih"));
    type("nih");
    EXPECT_EQ(Texts(filter.Apply(short_source, &short_candidates)),
              (std::vector<std::string>{"你好", "你"}));

    // Two lines can answer to the same short form; both are pinned.
    auto shared_list = New<ConfigList>();
    shared_list->Append(New<ConfigValue>("da zhuan\t大专"));
    shared_list->Append(New<ConfigValue>("da zhong\t大众"));
    ASSERT_TRUE(
        engine_->schema()->config()->SetItem("pin_cand_filter", shared_list));
    JsFilter shared(TicketFor("pin_cand_filter"), host_);

    CandidateList shared_candidates;
    auto shared_source = New<FifoTranslation>();
    for (const char* text : {"大", "大众", "大专"}) {
        shared_source->Append(
            New<SimpleCandidate>("daz", 0, 3, text, "", "daz"));
    }
    type("daz");
    EXPECT_EQ(Texts(shared.Apply(shared_source, &shared_candidates)),
              (std::vector<std::string>{"大专", "大众", "大"}));

    // A candidate whose code is the whole typed input is the best one for it,
    // so it comes out ahead of the pinned candidate that preceded it.
    auto single_list = New<ConfigList>();
    single_list->Append(New<ConfigValue>("l\t了 啦"));
    ASSERT_TRUE(
        engine_->schema()->config()->SetItem("pin_cand_filter", single_list));
    JsFilter single(TicketFor("pin_cand_filter"), host_);

    CandidateList mixed_candidates;
    auto mixed_source = New<FifoTranslation>();
    mixed_source->Append(New<SimpleCandidate>("le", 0, 2, "了", "", "l"));
    mixed_source->Append(New<SimpleCandidate>("le", 0, 2, "乐", "", "le"));
    mixed_source->Append(New<SimpleCandidate>("le", 0, 2, "啦", "", "l"));
    type("le");
    EXPECT_EQ(Texts(single.Apply(mixed_source, &mixed_candidates)),
              (std::vector<std::string>{"乐", "了", "啦"}));
}

TEST_F(SampleTest, F4Processor) {
    JsProcessor processor(TicketFor("f4_processor"), host_);
    Context* context = engine_->context();
    EXPECT_FALSE(context->get_option("simplified"));

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("F4")), kAccepted);
    EXPECT_TRUE(context->get_option("simplified"));

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("F4")), kAccepted);
    EXPECT_FALSE(context->get_option("simplified"));

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("a")), kNoop);
}

TEST_F(SampleTest, SingleFileLayout) {
    host_->runtime()->SetSharedNamespace(
        host_->runtime()->EvaluateModule(kSampleDir / "rime.js"));

    JsTranslator translator(TicketFor("filestamp_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("filestamp", Segment(0, 9)));
    ASSERT_EQ(texts.size(), 1U);
    EXPECT_NE(texts[0].find("sample"), std::string::npos) << texts[0];
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
