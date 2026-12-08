// A translator that turns a trigger into a menu of answers: a number spelled
// several ways, the spelling of the amount, notation and other bases.

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/config.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/translation.h>

#include <filesystem>
#include <string>
#include <vector>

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

class TranslatorTest : public GearTest {
protected:
    void SetUp() override {
        GearTest::SetUp();
        host_->runtime()->SetSearchPaths({kSampleDir / "js"});
        ASSERT_TRUE(engine_->schema()->config()->SetString(
            "recognizer/patterns/number", "^R(-|-?[0-9]+[.:]?[0-9]*)$"));
    }
};

TEST_F(TranslatorTest, SpellsANumberSeveralWays) {
    JsTranslator translator(TicketFor("number_conversion"), host_);
    Segment segment(0, 5);

    an<Translation> translation = translator.Query("R1234", segment);
    EXPECT_EQ(Texts(translation),
              (std::vector<std::string>{
                  "一千二百三十四", "壹仟贰佰叁拾肆元整", "壹仟贰佰叁拾肆",
                  "一千二百三十四元整", "1,234", "￥1,234.00", "1.234×10³",
                  "1.234E+03", "0x4D2", "0b10011010010", "0o2322"}));
    // The segment is tagged so the schema's other components see a number.
    EXPECT_EQ(segment.tags.count("number"), 1U);

    // Each candidate says which form it is.
    Segment named(0, 2);
    EXPECT_EQ(Comments(translator.Query("R7", named)),
              (std::vector<std::string>{
                  "〔小写〕", "〔大写〕", "〔繁体大写〕", "〔小写金额〕",
                  "〔千分计数〕", "〔人民币〕", "〔科学计数〕", "〔E计数〕",
                  "〔十六进制〕", "〔二进制〕", "〔八进制〕"}));
}

TEST_F(TranslatorTest, HandlesNegativeFractionAndRatio) {
    JsTranslator translator(TicketFor("number_conversion"), host_);

    Segment negative(0, 5);
    EXPECT_EQ(Texts(translator.Query("R-88.05", negative)),
              (std::vector<std::string>{"负八十八点〇五", "负捌拾捌点零伍",
                                        "-88.05", "(88.05)", "-8.805×10¹",
                                        "-8.805E+01", "-88.05×10⁰"}));

    Segment ratio(0, 3);
    EXPECT_EQ(Texts(translator.Query("R1:3", ratio)),
              (std::vector<std::string>{"1:3", "1∶3", "一比三"}));

    // A sign with no number yet is worth offering on its own.
    Segment pending(0, 2);
    EXPECT_EQ(Texts(translator.Query("R-", pending)),
              (std::vector<std::string>{"-"}));

    // Without the trigger there is nothing to spell.
    EXPECT_FALSE(translator.Query("1234", Segment(0, 4)));
    EXPECT_FALSE(translator.Query("Rabc", Segment(0, 4)));
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
