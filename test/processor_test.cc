// A processor that acts on the selection instead of on the input: two keys take
// one character out of the chosen candidate and put what is left back in the
// input, so the rest of the composition is not lost.

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/gear/translator_commons.h>
#include <rime/key_event.h>
#include <rime/menu.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/translation.h>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "gear/js_filter.h"
#include "gear/js_processor.h"
#include "gear_fixture.h"

#ifndef RIME_JS_SAMPLE_DIR
#error "RIME_JS_SAMPLE_DIR must point at the sample directory"
#endif

namespace rime {
namespace js {
namespace test {
namespace {

const std::filesystem::path kSampleDir = RIME_JS_SAMPLE_DIR;

// A syllabifier with fixed vertices, so a Phrase can be tested without a
// dictionary.
class FixedSyllabifier : public PhraseSyllabifier {
public:
    explicit FixedSyllabifier(std::vector<size_t> vertices)
        : vertices_(std::move(vertices)) {}

    Spans Syllabify(const Phrase* /*phrase*/) override {
        Spans spans;
        spans.set_vertices(std::vector<size_t>(vertices_));
        return spans;
    }

private:
    std::vector<size_t> vertices_;
};

an<Phrase> PhraseWithVertices(const std::string& text,
                              size_t start,
                              size_t end,
                              std::vector<size_t> vertices) {
    auto entry = New<DictEntry>();
    entry->text = text;
    auto phrase = New<Phrase>(nullptr, "phrase", start, end, entry);
    phrase->set_syllabifier(New<FixedSyllabifier>(std::move(vertices)));
    return phrase;
}

class ProcessorTest : public GearTest {
protected:
    void SetUp() override {
        GearTest::SetUp();
        host_->runtime()->SetSearchPaths({kSampleDir / "js"});

        Config* config = engine_->schema()->config();
        ASSERT_TRUE(config->SetString("key_binder/select_first_character",
                                      "bracketleft"));
        ASSERT_TRUE(config->SetString("key_binder/select_last_character",
                                      "bracketright"));
        processor_ =
            std::make_unique<JsProcessor>(TicketFor("select_character"), host_);
    }

    // A menu holding one candidate, as the processors would see it.
    void Select(const std::string& input, const std::string& text) {
        Context* context = engine_->context();
        context->set_input(input);
        Segment segment(0, input.length());
        segment.status = Segment::kGuess;
        segment.menu = New<Menu>();
        auto source = New<FifoTranslation>();
        source->Append(New<SimpleCandidate>("phrase", 0, input.length(), text));
        segment.menu->AddTranslation(source);
        segment.menu->Prepare(1);
        ASSERT_TRUE(context->composition().AddSegment(segment));
        ASSERT_TRUE(context->HasMenu());
    }

    // Appends a segment whose only candidate is `candidate`.
    void AddSegment(size_t start,
                    size_t end,
                    const an<Candidate>& candidate,
                    Segment::Status status = Segment::kSelected) {
        Segment segment(start, end);
        segment.status = status;
        segment.menu = New<Menu>();
        auto source = New<FifoTranslation>();
        source->Append(candidate);
        segment.menu->AddTranslation(source);
        segment.menu->Prepare(1);
        engine_->context()->composition().push_back(segment);
    }

    ProcessResult Process(const KeyEvent& key) {
        return processor_->ProcessKeyEvent(key);
    }

    std::unique_ptr<JsProcessor> processor_;
};

TEST_F(ProcessorTest, TakesTheFirstCharacter) {
    Select("nihao", "你好");
    EXPECT_EQ(Process(KeyEvent("bracketleft")), kAccepted);
    EXPECT_EQ(engine_->context()->commit_history().latest_text(), "你");
    EXPECT_TRUE(engine_->context()->input().empty());
}

TEST_F(ProcessorTest, TakesTheLastCharacter) {
    Select("nihao", "你好");
    EXPECT_EQ(Process(KeyEvent("bracketright")), kAccepted);
    EXPECT_EQ(engine_->context()->commit_history().latest_text(), "好");
    EXPECT_TRUE(engine_->context()->input().empty());
}

TEST_F(ProcessorTest, IgnoresOtherKeys) {
    Select("nihao", "你好");
    EXPECT_EQ(Process(KeyEvent("a")), kNoop);
    EXPECT_EQ(engine_->context()->input(), "nihao");
}

TEST_F(ProcessorTest, PartialCommitCutsAtASyllable) {
    JsProcessor processor(TicketFor("partial_commit"), host_);
    Context* context = engine_->context();
    context->set_input("nihaoa");
    AddSegment(0, 2, PhraseWithVertices("你", 0, 2, {0, 2}));
    AddSegment(2, 6, PhraseWithVertices("好嘛", 2, 6, {2, 4, 6}),
               Segment::kGuess);
    ASSERT_TRUE(context->HasMenu());

    // Ctrl+1 commits the first character of the selection, cuts the input after
    // the first syllable of the current segment, and keeps "oa".
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("Control+1")), kAccepted);
    EXPECT_EQ(context->commit_history().latest_text(), "你好");
    EXPECT_EQ(context->input(), "oa");
}

TEST_F(ProcessorTest, PartialCommitClampsTheCount) {
    JsProcessor processor(TicketFor("partial_commit"), host_);
    Context* context = engine_->context();
    context->set_input("nihaoa");
    AddSegment(0, 2, PhraseWithVertices("你", 0, 2, {0, 2}));
    AddSegment(2, 6, PhraseWithVertices("好嘛", 2, 6, {2, 4, 6}),
               Segment::kGuess);

    // Ctrl+0 asks for ten characters; the candidate has two.
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("Control+0")), kAccepted);
    EXPECT_EQ(context->commit_history().latest_text(), "你好嘛");
    EXPECT_TRUE(context->input().empty());
}

TEST_F(ProcessorTest, PartialCommitIgnoresAPlainDigit) {
    JsProcessor processor(TicketFor("partial_commit"), host_);
    Select("nihao", "你好");
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("1")), kNoop);
    EXPECT_EQ(engine_->context()->input(), "nihao");
}

TEST_F(ProcessorTest, PairsCommitTheClosingSymbol) {
    JsProcessor processor(TicketFor("pairs"), host_);
    Context* context = engine_->context();

    auto add_segment = [&]() -> bool {
        context->set_input("lh");
        Segment segment(0, 2);
        segment.status = Segment::kGuess;
        segment.menu = New<Menu>();
        auto source = New<FifoTranslation>();
        source->Append(New<SimpleCandidate>("phrase", 0, 2, "（"));
        source->Append(New<SimpleCandidate>("phrase", 0, 2, "a"));
        segment.menu->AddTranslation(source);
        segment.menu->Prepare(2);
        return context->composition().AddSegment(segment) && context->HasMenu();
    };

    // Space selects the first candidate, whose closing partner is "）".
    ASSERT_TRUE(add_segment());
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("space")), kAccepted);
    EXPECT_EQ(context->commit_history().latest_text(), "（）");
    EXPECT_TRUE(context->input().empty());

    // A candidate without a partner is left to the next processor.
    ASSERT_TRUE(add_segment());
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("2")), kNoop);
    EXPECT_EQ(context->input(), "lh");

    // A key that does not select a candidate does nothing either.
    ASSERT_TRUE(add_segment());
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("a")), kNoop);

    // No menu, no commit.
    context->Clear();
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("space")), kNoop);
}

TEST_F(ProcessorTest, DropsTheSelectedWordForTheFilter) {
    JsProcessor processor(TicketFor("cold_word_drop"), host_);
    Select("a", "我");
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("Control+d")), kAccepted);

    JsFilter filter(TicketFor("cold_word_drop"), host_);
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("phrase", 0, 1, "我"));
    source->Append(New<SimpleCandidate>("phrase", 0, 1, "你"));
    CandidateList candidates;
    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "你");
    EXPECT_FALSE(result->Next());
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
