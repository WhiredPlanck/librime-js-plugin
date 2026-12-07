// Runs the shipped samples through the real components, so the documentation,
// the samples and the contract cannot drift apart.

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/context.h>
#include <rime/key_event.h>
#include <rime/segmentation.h>
#include <rime/translation.h>

#include <filesystem>
#include <regex>

#include "gear/quickjs_filter.h"
#include "gear/quickjs_processor.h"
#include "gear/quickjs_segmentor.h"
#include "gear/quickjs_translator.h"
#include "gear_fixture.h"

#ifndef RIME_QUICKJS_SAMPLE_DIR
#error "RIME_QUICKJS_SAMPLE_DIR must point at the sample directory"
#endif

namespace rime {
namespace js {
namespace test {
namespace {

const std::filesystem::path kSampleDir = RIME_QUICKJS_SAMPLE_DIR;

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
    QuickJSTranslator translator(TicketFor("date_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("date", Segment(0, 4)));
    ASSERT_EQ(texts.size(), 2U);
    EXPECT_TRUE(std::regex_match(texts[0], std::regex("\\d{4}-\\d{2}-\\d{2}")))
        << texts[0];
    EXPECT_NE(texts[1].find("年"), std::string::npos) << texts[1];
}

TEST_F(SampleTest, TimeTranslator) {
    QuickJSTranslator translator(TicketFor("time_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("time", Segment(0, 4)));
    ASSERT_EQ(texts.size(), 1U);
    EXPECT_TRUE(std::regex_match(texts[0], std::regex("\\d{2}:\\d{2}:\\d{2}")))
        << texts[0];
}

TEST_F(SampleTest, NumberTranslator) {
    QuickJSTranslator translator(TicketFor("number_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("/123", Segment(0, 4)));
    ASSERT_EQ(texts.size(), 1U);
    EXPECT_EQ(texts[0], "壹佰贰拾叁");
}

TEST_F(SampleTest, DateSegmentor) {
    QuickJSSegmentor segmentor(TicketFor("date_segmentor"), host_);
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
    QuickJSFilter filter(TicketFor("drop_short_filter"), host_);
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

TEST_F(SampleTest, F4Processor) {
    QuickJSProcessor processor(TicketFor("f4_processor"), host_);
    Context* context = engine_->context();
    EXPECT_FALSE(context->get_option("simplified"));

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("F4")), kAccepted);
    EXPECT_TRUE(context->get_option("simplified"));

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("F4")), kAccepted);
    EXPECT_FALSE(context->get_option("simplified"));

    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("a")), kNoop);
}

TEST_F(SampleTest, SingleFileLayout) {
    host_->runtime()->SetLegacyNamespace(
        host_->runtime()->EvaluateModule(kSampleDir / "rime.js"));

    QuickJSTranslator translator(TicketFor("filestamp_translator"), host_);
    const std::vector<std::string> texts =
        Texts(translator.Query("filestamp", Segment(0, 9)));
    ASSERT_EQ(texts.size(), 1U);
    EXPECT_NE(texts[0].find("sample"), std::string::npos) << texts[0];
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
