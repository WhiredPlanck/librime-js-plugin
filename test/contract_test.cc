// The behaviour the v2 contract promises at the four entry points, checked
// against real gears rather than in isolation. See doc/contract-tests.md.

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/component.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/dict/vocabulary.h>
#include <rime/gear/translator_commons.h>
#include <rime/key_event.h>
#include <rime/language.h>
#include <rime/menu.h>
#include <rime/registry.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/service.h>
#include <rime/translation.h>
#include <rime/translator.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "bindings/offsets.h"
#include "dictionary_fixture.h"
#include "gear/js_filter.h"
#include "gear/js_segmentor.h"
#include "gear/js_processor.h"
#include "gear/js_translator.h"
#include "gear_fixture.h"
#include "lib/js/value.h"
#include "log_file.h"

namespace rime {
namespace js {
namespace test {
namespace {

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

an<FifoTranslation> ThreeCandidates() {
    auto source = New<FifoTranslation>();
    for (const char* text : {"a", "b", "c"}) {
        source->Append(New<SimpleCandidate>("abc", 0, 3, text));
    }
    return source;
}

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

// A test-only native translator whose translation records each pull, so lazy
// native queries can be checked for work they do not do.
constexpr const char* kCountingTranslator = "contract_counting_translator";
constexpr size_t kCountingCandidates = 1001;

int counting_queries = 0;
int counting_peeks = 0;
int counting_nexts = 0;
int counting_destroyed = 0;

class CountingTranslation : public Translation {
public:
    explicit CountingTranslation(size_t count) : count_(count) {
        set_exhausted(count_ == 0);
    }

    ~CountingTranslation() override { ++counting_destroyed; }

    bool Next() override {
        ++counting_nexts;
        ++index_;
        if (index_ >= count_) {
            set_exhausted(true);
        }
        return !exhausted();
    }

    an<Candidate> Peek() override {
        if (exhausted()) {
            return nullptr;
        }
        ++counting_peeks;
        return New<SimpleCandidate>("counting", 0, 1,
                                    "c" + std::to_string(index_));
    }

private:
    size_t count_;
    size_t index_ = 0;
};

class CountingTranslator : public Translator {
public:
    using Translator::Translator;

    an<Translation> Query(const string& /*input*/,
                          const Segment& /*segment*/) override {
        ++counting_queries;
        return New<CountingTranslation>(kCountingCandidates);
    }
};

class ScopedCountingTranslator {
public:
    ScopedCountingTranslator() {
        Registry::instance().Register(kCountingTranslator,
                                      new Component<CountingTranslator>);
        counting_queries = 0;
        counting_peeks = 0;
        counting_nexts = 0;
        counting_destroyed = 0;
    }

    ~ScopedCountingTranslator() {
        Registry::instance().Unregister(kCountingTranslator);
    }
};

// The translation owns its Language, so closing the query destroys it. A
// candidate view must not keep a pointer into it for later metadata reads.
class LanguageTranslation : public FifoTranslation {
public:
    LanguageTranslation() : language_("contract_language") {
        auto entry = New<DictEntry>();
        entry->text = "phrase";
        entry->weight = 1.5;
        entry->commit_count = 3;
        Append(New<Phrase>(&language_, "phrase", 0, 1, entry));
    }

private:
    Language language_;
};

constexpr const char* kLanguageTranslator = "contract_language_translator";

class LanguageTranslator : public Translator {
public:
    using Translator::Translator;

    an<Translation> Query(const string& /*input*/,
                          const Segment& /*segment*/) override {
        return New<LanguageTranslation>();
    }
};

class ScopedLanguageTranslator {
public:
    ScopedLanguageTranslator() {
        Registry::instance().Register(kLanguageTranslator,
                                      new Component<LanguageTranslator>);
    }

    ~ScopedLanguageTranslator() {
        Registry::instance().Unregister(kLanguageTranslator);
    }
};

// A test-only native translator whose candidate spans the query's bytes from
// the segment start. A trailing "!" makes the span overrun the query input.
constexpr const char* kExtentTranslator = "contract_extent_translator";

class ExtentTranslator : public Translator {
public:
    using Translator::Translator;

    an<Translation> Query(const string& input,
                          const Segment& segment) override {
        const size_t start = static_cast<size_t>(segment.start);
        size_t end = start + input.size();
        if (!input.empty() && input.back() == '!') {
            ++end;
        }
        auto source = New<FifoTranslation>();
        source->Append(New<SimpleCandidate>("extent", start, end, input));
        return source;
    }
};

class ScopedExtentTranslator {
public:
    ScopedExtentTranslator() {
        Registry::instance().Register(kExtentTranslator,
                                      new Component<ExtentTranslator>);
    }

    ~ScopedExtentTranslator() {
        Registry::instance().Unregister(kExtentTranslator);
    }
};

// What the menu does: ask the filter about the segment, then apply it.
// Runs a filter on a three-character segment of the engine's own composition,
// which is where rime keeps it for the life of the translation.
an<Translation> RunFilter(Engine* engine,
                          JsFilter& filter,
                          an<Translation> source) {
    Segmentation& composition = engine->context()->composition();
    engine->context()->set_input("abc");
    composition.clear();
    composition.AddSegment(Segment(0, 3));
    if (!filter.AppliesToSegment(&composition.back())) {
        return nullptr;
    }
    CandidateList candidates;
    return filter.Apply(std::move(source), &candidates);
}

TEST_F(GearTest, TranslatorThatDeclinesIsNotAnError) {
    WriteModule("declining_translator", R"(
        export function create() {
            return { translate() {} };
        })");
    JsTranslator translator(TicketFor("declining_translator"), host_);
    EXPECT_FALSE(translator.Query("x", Segment(0, 1)));
    EXPECT_FALSE(LogHas("declining_translator' failed"));
}

TEST_F(GearTest, PartialTranslationKeepsWhatWasYielded) {
    WriteModule("failing_translator", R"(
        export function create() {
            return {
                *translate() {
                    yield "kept";
                    throw new Error("boom");
                },
            };
        })");
    JsTranslator translator(TicketFor("failing_translator"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"kept"}));
}

TEST_F(GearTest, NativeTranslatorRangesUseCompositionInput) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"ni"};
    WritePrism(deployer.staging_dir, "native_query", syllabary);
    WriteTable(deployer.staging_dir, "native_query", syllabary, "ni", "你");

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("native_query/dictionary", "native_query"));
    ASSERT_TRUE(config->SetString("native_query/prism", "native_query"));
    ASSERT_TRUE(config->SetBool("native_query/enable_completion", true));

    WriteModule("native_query_ranges", R"(
        export function create({ engine }) {
            const table = engine.translator("table_translator",
                                            { namespace: "native_query" });
            return {
                *translate(input, segment) {
                    for (const query of ["ni", "n"]) {
                        const hits = table.query(query, segment);
                        const ranges = hits
                            .map((cand) => `${cand.text}@${cand.start}:${cand.end}@` +
                                `${cand.queryRange.start}:${cand.queryRange.end}`)
                            .join(",");
                        yield `${query}:${ranges}`;
                    }
                },
            };
        })");

    Context* context = engine_->context();
    context->Clear();
    // "你ni" is five UTF-8 bytes but three JavaScript string indices. The
    // segment starts after the three-byte character, and querying "n" asks
    // for one byte of that second segment.
    context->set_input("\xe4\xbd\xa0ni");
    Segment segment(3, 5);
    segment.tags.insert("abc");

    JsTranslator translator(TicketFor("native_query_ranges"), host_);
    EXPECT_EQ(Texts(translator.Query("ni", segment)),
              (std::vector<std::string>{"ni:你@1:3@0:2", "n:你@1:2@0:1"}));
}

TEST_F(GearTest, NativeTranslatorQueryRangeKeepsQueryBeyondComposition) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"ni"};
    WritePrism(deployer.staging_dir, "native_long_query", syllabary);
    WriteTable(deployer.staging_dir, "native_long_query", syllabary, "ni",
               "你");

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(
        config->SetString("native_long_query/dictionary", "native_long_query"));
    ASSERT_TRUE(
        config->SetString("native_long_query/prism", "native_long_query"));
    ASSERT_TRUE(config->SetBool("native_long_query/enable_completion", true));

    WriteModule("native_long_query", R"(
        export function create({ engine }) {
            const table = engine.translator("table_translator",
                                            { namespace: "native_long_query" });
            return {
                *translate(input, segment) {
                    const candidate = table.query("ni", segment)[0];
                    yield {
                        text: [
                            candidate.start,
                            candidate.end,
                            JSON.stringify(candidate.queryRange),
                        ].join("|"),
                    };
                },
            };
        })");

    Context* context = engine_->context();
    context->Clear();
    context->set_input("n");
    Segment segment(0, 1);
    segment.tags.insert("abc");

    JsTranslator translator(TicketFor("native_long_query"), host_);
    EXPECT_EQ(Texts(translator.Query("x", segment)),
              (std::vector<std::string>{R"(0|1|{"start":0,"end":2})"}));
}

TEST_F(GearTest, NativeTranslatorQueryRangeUsesQueryCoordinates) {
    ScopedExtentTranslator registered;
    WriteModule("native_query_origin", R"(
        export function create({ engine }) {
            const native = engine.translator("contract_extent_translator");
            return {
                *translate(input, segment) {
                    const hits = native.query("你n", segment);
                    const first = hits[0];
                    const quality = first.with({ quality: 7 });
                    const rewritten = first.with({ start: 2, end: 2 });
                    const encoded = JSON.stringify;
                    yield {
                        text: [
                            first.start,
                            first.end,
                            encoded(first.queryRange),
                            encoded(quality.queryRange),
                            encoded(rewritten.queryRange),
                            encoded(first.genuine.queryRange),
                        ].join("|"),
                    };
                    yield {
                        text: encoded(
                            native.query("你n!", segment)[0].queryRange),
                    };
                    const iterator = native.iterate("你n", segment);
                    const saved = iterator.next().value;
                    iterator.return();
                    yield { text: encoded(saved.queryRange) };
                },
            };
        })");

    Context* context = engine_->context();
    context->Clear();
    context->set_input("\xf0\x9f\x98\x80n");
    Segment segment(4, 5);

    JsTranslator translator(TicketFor("native_query_origin"), host_);
    EXPECT_EQ(
        Texts(translator.Query("x", segment)),
        (std::vector<std::string>{
            R"(2|3|{"start":0,"end":2}|{"start":0,"end":2}|{"start":0,"end":2}|{"start":0,"end":2})",
            "null",
            R"({"start":0,"end":2})",
        }));
}

TEST_F(GearTest, NativeTranslatorQueryRangeSurvivesWith) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"ni"};
    WritePrism(deployer.staging_dir, "native_origin_rewrite", syllabary);
    WriteTable(deployer.staging_dir, "native_origin_rewrite", syllabary, "ni",
               "你");

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("native_origin_rewrite/dictionary",
                                  "native_origin_rewrite"));
    ASSERT_TRUE(config->SetString("native_origin_rewrite/prism",
                                  "native_origin_rewrite"));
    ASSERT_TRUE(
        config->SetBool("native_origin_rewrite/enable_completion", true));

    WriteModule("native_origin_rewrite", R"(
        export function create({ engine }) {
            const table = engine.translator("table_translator",
                                            { namespace: "native_origin_rewrite" });
            return {
                *translate(input, segment) {
                    const original = table.query("n", segment)[0];
                    const changed = original.with({
                        start: 0,
                        end: 1,
                        comment: "kept",
                    });
                    yield {
                        text: JSON.stringify([
                            original.queryRange,
                            changed.queryRange,
                            changed.genuine.queryRange,
                            original.toJSON().queryRange,
                        ]),
                    };
                },
            };
        })");

    Context* context = engine_->context();
    context->Clear();
    context->set_input("\xe4\xbd\xa0ni");
    Segment segment(3, 5);
    segment.tags.insert("abc");

    JsTranslator translator(TicketFor("native_origin_rewrite"), host_);
    EXPECT_EQ(
        Texts(translator.Query("x", segment)),
        (std::vector<std::string>{
            R"([{"start":0,"end":1},{"start":0,"end":1},{"start":0,"end":1},null])"}));
}

TEST_F(GearTest, NativeTranslatorCandidateRangeCanBeRewritten) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"ni"};
    WritePrism(deployer.staging_dir, "native_range", syllabary);
    WriteTable(deployer.staging_dir, "native_range", syllabary, "ni", "你");

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("native_range/dictionary", "native_range"));
    ASSERT_TRUE(config->SetString("native_range/prism", "native_range"));
    ASSERT_TRUE(config->SetBool("native_range/enable_completion", true));

    WriteModule("native_range_rewrite", R"(
        export function create({ engine }) {
            const table = engine.translator("table_translator",
                                            { namespace: "native_range" });
            return {
                *translate(input, segment) {
                    for (const candidate of table.query("n", segment)) {
                        yield candidate.with({ end: 3, preedit: input });
                    }
                },
            };
        })");

    Context* context = engine_->context();
    context->Clear();
    context->set_input("\xe4\xbd\xa0ni");
    Segment segment(3, 5);
    segment.tags.insert("abc");

    JsTranslator translator(TicketFor("native_range_rewrite"), host_);
    an<Translation> translation = translator.Query("ni", segment);
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    const an<Candidate> candidate = translation->Peek();
    EXPECT_EQ(candidate->text(), "你");
    EXPECT_EQ(candidate->preedit(), "ni");
    EXPECT_EQ(candidate->start(), 3u);
    EXPECT_EQ(candidate->end(), 5u);
    const an<Candidate> genuine = Candidate::GetGenuineCandidate(candidate);
    EXPECT_TRUE(As<Phrase>(genuine));
    EXPECT_EQ(genuine->start(), 3u);
    EXPECT_EQ(genuine->end(), 4u);
}

TEST_F(GearTest, NativeTranslatorIteratePullsCandidatesOneAtATime) {
    ScopedCountingTranslator registered;
    WriteModule("lazy_iter_probe", R"(
        export function create({ engine }) {
            const native = engine.translator("contract_counting_translator");
            return {
                *translate(input, segment) {
                    const iterator = native.iterate(input, segment);
                    const first = iterator.next();
                    const iterable = iterator[Symbol.iterator]() === iterator;
                    const second = iterator.next();
                    const closed = iterator.return();
                    const after = iterator.next();
                    const again = iterator.return();
                    yield {
                        text: `${first.done}:${first.value.text}|${iterable}|` +
                              `${second.value.text}|${closed.done}:${after.done}:${again.done}`,
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("lazy_iter_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "false:c0|true|c1|true:true:true");
    // Two candidates were asked for and one advance was needed to reach the
    // second. Closing released the native translation at once.
    EXPECT_EQ(counting_queries, 1);
    EXPECT_EQ(counting_peeks, 2);
    EXPECT_EQ(counting_nexts, 1);
    EXPECT_EQ(counting_destroyed, 1);
}

TEST_F(GearTest, NativeTranslatorIterateHasNoDefaultSnapshotLimit) {
    ScopedCountingTranslator registered;
    WriteModule("lazy_iter_all", R"(
        export function create({ engine }) {
            const native = engine.translator("contract_counting_translator");
            return {
                *translate(input, segment) {
                    const candidates = [...native.iterate(input, segment)];
                    yield { text: String(candidates.length) };
                },
            };
        })");

    JsTranslator translator(TicketFor("lazy_iter_all"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"1001"}));
    EXPECT_EQ(counting_queries, 1);
    EXPECT_EQ(counting_peeks, 1001);
    EXPECT_EQ(counting_nexts, 1001);
    EXPECT_EQ(counting_destroyed, 1);
}

TEST_F(GearTest, NativeTranslatorIterateClosesWhenForOfBreaks) {
    ScopedCountingTranslator registered;
    WriteModule("lazy_iter_break", R"(
        export function create({ engine }) {
            const native = engine.translator("contract_counting_translator");
            return {
                *translate(input, segment) {
                    let text = "";
                    for (const candidate of native.iterate(input, segment)) {
                        text = candidate.text;
                        break;
                    }
                    yield { text };
                },
            };
        })");

    JsTranslator translator(TicketFor("lazy_iter_break"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"c0"}));
    EXPECT_EQ(counting_queries, 1);
    EXPECT_EQ(counting_peeks, 1);
    EXPECT_EQ(counting_nexts, 0);
    EXPECT_EQ(counting_destroyed, 1);
}

TEST_F(GearTest, NativeTranslatorIterateLimitsAndKeepsRanges) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"ni"};
    WritePrism(deployer.staging_dir, "native_lazy", syllabary);
    const auto found = syllabary.find("ni");
    ASSERT_NE(found, syllabary.end());
    const auto id =
        static_cast<SyllableId>(std::distance(syllabary.begin(), found));
    Vocabulary vocabulary;
    for (const char* text : {"你", "泥", "尼", "拟"}) {
        ASSERT_TRUE(vocabulary.AddEntry(text, &id, 1, 1.0));
    }
    {
        Table table(deployer.staging_dir / "native_lazy.table.bin");
        ASSERT_TRUE(
            table.Build(syllabary, vocabulary, vocabulary.entries.size()));
        ASSERT_TRUE(table.Save());
    }

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("native_lazy/dictionary", "native_lazy"));
    ASSERT_TRUE(config->SetString("native_lazy/prism", "native_lazy"));
    ASSERT_TRUE(config->SetBool("native_lazy/enable_completion", true));

    WriteModule("lazy_iter_limits", R"(
        export function create({ engine }) {
            const table = engine.translator("table_translator",
                                            { namespace: "native_lazy" });
            return {
                *translate(input, segment) {
                    const failures = [];
                    const all = [...table.iterate(input, segment)];
                    if (all.length !== 4) {
                        failures.push(`all:${all.length}`);
                    }
                    if (!all.every((cand) =>
                        cand.start === 1 && cand.end === 3 &&
                        cand.queryRange &&
                        cand.queryRange.start === 0 &&
                        cand.queryRange.end === 2)) {
                        failures.push("ranges");
                    }
                    const limited = [...table.iterate(input, segment, 2)];
                    if (limited.length !== 2) {
                        failures.push(`limited:${limited.length}`);
                    }
                    const none = [...table.iterate(input, segment, 0)];
                    if (none.length !== 0) {
                        failures.push(`zero:${none.length}`);
                    }
                    if (table.query(input, segment, 2).length !== 2 ||
                        table.query(input, segment, 0).length !== 0) {
                        failures.push("query-limits");
                    }
                    for (const bad of [-1, 1.5, NaN, Infinity, 100001, "2"]) {
                        let rejectedQuery = false;
                        try { table.query(input, segment, bad); }
                        catch (error) {
                            rejectedQuery = error instanceof RangeError ||
                                error instanceof TypeError;
                        }
                        let rejectedIterate = false;
                        try { table.iterate(input, segment, bad); }
                        catch (error) {
                            rejectedIterate = error instanceof RangeError ||
                                error instanceof TypeError;
                        }
                        if (!rejectedQuery || !rejectedIterate) {
                            failures.push(`invalid-limit:${String(bad)}`);
                        }
                    }
                    let consumed = 0;
                    for (const candidate of table.iterate(input, segment)) {
                        consumed++;
                        break;
                    }
                    if (consumed !== 1) {
                        failures.push(`break:${consumed}`);
                    }
                    const iterator = table.iterate(input, segment);
                    const first = iterator.next();
                    const second = iterator.next();
                    if (first.done || second.done ||
                        !first.value || !second.value) {
                        failures.push("next");
                    }
                    if (iterator[Symbol.iterator]() !== iterator) {
                        failures.push("iterable");
                    }
                    if (!iterator.return().done || !iterator.next().done) {
                        failures.push("close");
                    }
                    // A view from the iterator stays usable after closing it.
                    if (first.value.start !== 1 || first.value.end !== 3 ||
                        !first.value.text || !first.value.queryRange ||
                        first.value.queryRange.start !== 0 ||
                        first.value.queryRange.end !== 2) {
                        failures.push("saved");
                    }
                    let threw = false;
                    try {
                        table.iterate();
                    } catch (error) {
                        threw = String(error.message).includes("requires an input");
                    }
                    if (!threw) {
                        failures.push("input");
                    }
                    yield { text: failures.length ? failures.join("; ") : "ok" };
                },
            };
        })");

    Context* context = engine_->context();
    context->Clear();
    context->set_input("\xe4\xbd\xa0ni");
    Segment segment(3, 5);
    segment.tags.insert("abc");

    JsTranslator translator(TicketFor("lazy_iter_limits"), host_);
    EXPECT_EQ(Texts(translator.Query("ni", segment)),
              (std::vector<std::string>{"ok"}));
}

TEST_F(GearTest, NativeTranslatorIterateIsRefusedAfterComponentDestroyed) {
    ScopedCountingTranslator registered;
    WriteModule("lazy_iter_hoarder", R"(
        export function create({ engine }) {
            const native = engine.translator("contract_counting_translator");
            globalThis.keptIterator = native.iterate("x");
            return {};
        })");
    WriteModule("lazy_iter_reader", R"(
        export function create() {
            return {
                *translate() {
                    let message = "";
                    try {
                        globalThis.keptIterator.next();
                        message = "allowed";
                    } catch (error) {
                        message = String(error.message).includes("no longer live")
                            ? "refused"
                            : String(error.message);
                    }
                    const closed = globalThis.keptIterator.return();
                    const after = globalThis.keptIterator.next();
                    yield { text: `${message}:${closed.done}:${after.done}` };
                },
            };
        })");

    {
        JsTranslator old(TicketFor("lazy_iter_hoarder"), host_);
    }
    JsTranslator reader(TicketFor("lazy_iter_reader"), host_);
    EXPECT_EQ(Texts(reader.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"refused:true:true"}));
    EXPECT_EQ(counting_queries, 1);
    EXPECT_EQ(counting_destroyed, 1);
}

TEST_F(GearTest, NativeCandidatePhraseMetadataOutlivesItsQuery) {
    ScopedLanguageTranslator registered;
    WriteModule("phrase_lifetime_probe", R"(
        export function create({ engine }) {
            const native = engine.translator("contract_language_translator");
            return {
                *translate() {
                    const candidate = native.query("x")[0];
                    const derived = candidate.with({ comment: "changed" });
                    const iterator = native.iterate("x");
                    const lazy = iterator.next().value;
                    iterator.return();
                    yield {
                        text: [
                            candidate.kind,
                            candidate.phrase.language,
                            candidate.phrase.weight,
                            candidate.phrase.commitCount,
                            derived.phrase === null,
                            derived.genuine.phrase.language,
                            lazy.phrase.language,
                        ].join("|"),
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("phrase_lifetime_probe"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{
                  "phrase|contract_language|1.5|3|true|contract_language|"
                  "contract_language"}));
}

TEST_F(GearTest, FilterWithoutAResultLeavesTheUpstreamAlone) {
    WriteModule("undefined_filter", R"(
        export function create() {
            return { filter() { return undefined; } };
        })");
    JsFilter filter(TicketFor("undefined_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"a", "b", "c"}));
}

TEST_F(GearTest, FilterResultThatIsNotATranslationLeavesTheUpstreamAlone) {
    WriteModule("number_filter", R"(
        export function create() {
            return { filter() { return 7; } };
        })");
    JsFilter filter(TicketFor("number_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"a", "b", "c"}));
}

TEST_F(GearTest, FilterReplaysWhatTheScriptConsumed) {
    WriteModule("greedy_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        yield candidate;
                        throw new Error("boom");
                    }
                },
            };
        })");
    JsFilter filter(TicketFor("greedy_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"a", "b", "c"}));
}

TEST_F(GearTest, FilterReplaysAfterReadingAhead) {
    WriteModule("lookahead_filter", R"(
        export function create() {
            return {
                filter(translation) {
                    const all = [...translation];
                    throw new Error("boom");
                },
            };
        })");
    JsFilter filter(TicketFor("lookahead_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"a", "b", "c"}));
}

TEST_F(GearTest, ReadingOnPicksUpWhereTheLastLoopStopped) {
    WriteModule("resume_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        yield candidate;
                        break;
                    }
                    for (const candidate of translation) {
                        yield candidate;
                    }
                },
            };
        })");
    JsFilter filter(TicketFor("resume_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"a", "b", "c"}));
}

TEST_F(GearTest, FilterKeepsTheSameCandidate) {
    WriteModule("passthrough_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) yield candidate;
                },
            };
        })");

    auto entry = New<DictEntry>();
    entry->text = "词";
    auto phrase = New<Phrase>(nullptr, "phrase", 0, 1, entry);
    auto source = New<FifoTranslation>();
    source->Append(phrase);

    JsFilter filter(TicketFor("passthrough_filter"), host_);
    an<Translation> result = RunFilter(engine_.get(), filter, source);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "词");
    // Keeping the candidate means keeping the object, so learning's own
    // predicate still recognizes it.
    an<Candidate> genuine = Candidate::GetGenuineCandidate(result->Peek());
    EXPECT_TRUE(As<Phrase>(genuine));
    EXPECT_EQ(genuine.get(), static_cast<Candidate*>(phrase.get()));
}

TEST_F(GearTest, CandidateSyllablesComeFromTheSyllabifier) {
    WriteModule("syllable_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        yield { text: JSON.stringify(candidate.syllables) };
                    }
                },
            };
        })");

    auto entry = New<DictEntry>();
    entry->text = "没有音节";
    auto source = New<FifoTranslation>();
    source->Append(PhraseWithVertices("你好吗", 0, 3, {0, 1, 3}));
    source->Append(New<Phrase>(nullptr, "phrase", 0, 3, entry));
    source->Append(New<SimpleCandidate>("abc", 0, 3, "abc"));

    JsFilter filter(TicketFor("syllable_filter"), host_);
    // A Phrase exposes its syllabifier's vertices, a Phrase without one is
    // unknown (null), and any other candidate is one span of its own range.
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, source)),
              (std::vector<std::string>{
                  R"([{"start":0,"end":1},{"start":1,"end":3}])", "null",
                  R"([{"start":0,"end":3}])"}));
}

TEST_F(GearTest, CandidateSyllablesSurviveAShadow) {
    WriteModule("syllable_shadow_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        const derived = candidate.with({ text: "改" });
                        const spans = [candidate.syllables, derived.syllables];
                        yield { text: JSON.stringify(spans) };
                    }
                },
            };
        })");

    auto source = New<FifoTranslation>();
    source->Append(PhraseWithVertices("你好吗", 0, 3, {0, 2, 3}));

    JsFilter filter(TicketFor("syllable_shadow_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, source)),
              (std::vector<std::string>{
                  R"([[{"start":0,"end":2},{"start":2,"end":3}],)"
                  R"([{"start":0,"end":2},{"start":2,"end":3}]])"}));
}

TEST_F(GearTest, CompositionSyllablesUnionTheSelectedCandidates) {
    Context* context = engine_->context();
    context->set_input("nihao");
    auto add_segment = [&](size_t start, size_t end,
                           const an<Candidate>& candidate) {
        Segment segment(start, end);
        segment.status = Segment::kSelected;
        segment.menu = New<Menu>();
        auto source = New<FifoTranslation>();
        source->Append(candidate);
        segment.menu->AddTranslation(source);
        segment.menu->Prepare(1);
        context->composition().push_back(segment);
    };
    add_segment(0, 2, PhraseWithVertices("你", 0, 2, {0, 2}));
    add_segment(2, 5, PhraseWithVertices("好嘛", 2, 5, {2, 3, 5}));

    WriteModule("composition_syllable_reader", R"(
        export function create({ engine }) {
            return {
                *translate() {
                    const spans = engine.context.composition.syllables;
                    yield { text: JSON.stringify(spans) };
                },
            };
        })");
    JsTranslator translator(TicketFor("composition_syllable_reader"), host_);
    EXPECT_EQ(
        Texts(translator.Query("x", Segment(0, 3))),
        (std::vector<std::string>{
            R"([{"start":0,"end":2},{"start":2,"end":3},{"start":3,"end":5}])"}));
}

TEST_F(GearTest, CandidateViewHasExactlyTheDocumentedShape) {
    WriteModule("locked_shape_filter", R"(
        import { Candidate, Segment } from "rime";

        const methods = ["toJSON", "with"];
        const fields = ["text", "comment", "preedit", "type", "quality", "kind", "phrase", "start", "end", "source", "genuine", "queryRange", "syllables"];
        // A copy is data: provenance is not part of it.
        const data = ["text", "comment", "preedit", "type", "quality", "start", "end"];
        const absent = ["toPhrase", "toSentence", "getGenuine", "getGenuineCandidates",
                        "append", "toShadowCandidate", "toUniquifiedCandidate",
                        "dynamicType"];

        for (const type of [Candidate, Segment]) {
            let refused = false;
            try { new type(); } catch { refused = true; }
            if (!refused) throw new Error(`${type.name} can be constructed`);
        }

        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        if (Object.getOwnPropertyNames(candidate).length !== 0) {
                            throw new Error("a view carries own fields");
                        }
                        // The prototype holds the fields, the two methods and
                        // the constructor, and nothing else.
                        const found = Object.getOwnPropertyNames(
                            Object.getPrototypeOf(candidate)).sort();
                        const expected = [...fields, ...methods, "constructor"].sort();
                        if (found.join() !== expected.join()) {
                            throw new Error(`view prototype is ${found}`);
                        }
                        if (!Object.isFrozen(candidate)) throw new Error("view is not frozen");
                        if (!(candidate instanceof Candidate)) throw new Error("view type");
                        const listed = [];
                        for (const key in candidate) listed.push(key);
                        if (listed.length) throw new Error(`view enumerates ${listed}`);
                        const extra = absent.filter((name) => name in candidate);
                        if (extra.length) throw new Error(`view grew ${extra}`);
                        const keys = Object.keys(JSON.parse(JSON.stringify(candidate))).sort();
                        if (keys.join() !== [...data].sort().join()) {
                            throw new Error(`view fields are ${keys}`);
                        }
                        if (candidate.source !== candidate.type) {
                            throw new Error(`source is ${candidate.source}`);
                        }
                        if (candidate.queryRange !== null) {
                            throw new Error("a non-query view has a queryRange");
                        }
                        if (candidate.genuine.type !== candidate.type) {
                            throw new Error(`genuine is ${candidate.genuine.type}`);
                        }
                        yield candidate.with({ comment: "checked" });
                    }
                },
            };
        })");

    JsFilter filter(TicketFor("locked_shape_filter"), host_);
    an<Translation> result =
        RunFilter(engine_.get(), filter, ThreeCandidates());
    for (const char* text : {"a", "b", "c"}) {
        ASSERT_TRUE(result->Peek());
        EXPECT_EQ(result->Peek()->text(), text);
        // A throw would fall back to the untouched upstream, which has no
        // comment.
        EXPECT_EQ(result->Peek()->comment(), "checked");
        result->Next();
    }
    EXPECT_FALSE(result->Peek());
}

TEST_F(GearTest, CandidateViewHasNoOwnFields) {
    WriteModule("shape_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    const [candidate] = [...translation];
                    const json = JSON.parse(JSON.stringify(candidate));
                    yield {
                        text: [
                            Object.getOwnPropertyNames(candidate).length === 0,
                            json.text === "a" && json.comment === "",
                            json.type === "abc" && json.start === 0,
                            json.end === 3 && json.quality === 0,
                            json.preedit === "",
                            candidate.text === "a" && candidate.type === "abc",
                        ].join(","),
                    };
                },
            };
        })");
    JsFilter filter(TicketFor("shape_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"true,true,true,true,true,true"}));
}

TEST_F(GearTest, SpreadCandidateIsRefused) {
    WriteModule("spreading_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    const [candidate] = [...translation];
                    yield { ...candidate };
                },
            };
        })");
    JsFilter filter(TicketFor("spreading_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"a", "b", "c"}));
    EXPECT_TRUE(LogHas("use candidate.with"));
}

TEST_F(GearTest, JsonRoundTripMakesANewCandidate) {
    WriteModule("round_trip_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    const [candidate] = [...translation];
                    yield JSON.parse(JSON.stringify(candidate));
                },
            };
        })");
    auto source = ThreeCandidates();
    an<Candidate> first = source->Peek();
    JsFilter filter(TicketFor("round_trip_filter"), host_);
    an<Translation> result = RunFilter(engine_.get(), filter, source);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "a");
    EXPECT_NE(result->Peek().get(), first.get());
}

TEST_F(GearTest, WithKeepsIdentityAndOverridesOnlyItsFields) {
    WriteModule("rewriting_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        yield candidate.with({
                            comment: `#${candidate.text}`,
                            preedit: `<${candidate.text}>`,
                            quality: 42,
                        });
                    }
                },
            };
        })");
    JsFilter filter(TicketFor("rewriting_filter"), host_);
    an<Translation> result =
        RunFilter(engine_.get(), filter, ThreeCandidates());
    ASSERT_TRUE(result);
    std::vector<std::string> comments;
    std::vector<std::string> preedits;
    std::vector<std::string> types;
    std::vector<double> qualities;
    while (!result->exhausted()) {
        if (const an<Candidate> candidate = result->Peek()) {
            comments.push_back(candidate->comment());
            preedits.push_back(candidate->preedit());
            types.push_back(candidate->type());
            qualities.push_back(candidate->quality());
        }
        result->Next();
    }
    EXPECT_EQ(comments, (std::vector<std::string>{"#a", "#b", "#c"}));
    EXPECT_EQ(preedits, (std::vector<std::string>{"<a>", "<b>", "<c>"}));
    EXPECT_EQ(types, (std::vector<std::string>{"abc", "abc", "abc"}));
    EXPECT_EQ(qualities, (std::vector<double>{42, 42, 42}));
}

TEST_F(GearTest, GenuineUnwrapsWhatTheFilterBuilt) {
    WriteModule("shadowing_filter", R"(
export function create() {
    return {
        *filter(translation) {
            for (const candidate of translation) {
                const shadow = candidate.with({ type: "hint", text: "shadow" });
                yield {
                    text: `${shadow.type}/${shadow.source}/${shadow.genuine.type}/${shadow.genuine.text}`,
                };
            }
        },
    };
}
)");
    JsFilter filter(TicketFor("shadowing_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"hint/abc/abc/a", "hint/abc/abc/b",
                                        "hint/abc/abc/c"}));
}

TEST_F(GearTest, WithRefusesFieldsItCannotOwn) {
    WriteModule("rejecting_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    const [candidate] = [...translation];
                    let message = "";
                    try {
                        candidate.with({ source: "x" });
                    } catch (error) {
                        message = error.message;
                    }
                    yield {
                        text: message.includes("only text, comment")
                            ? "rejected"
                            : message,
                    };
                    yield candidate.with({});
                },
            };
        })");
    JsFilter filter(TicketFor("rejecting_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"rejected", "a"}));
}

TEST_F(GearTest, WithRewritesRangeAndKeepsGenuinePhrase) {
    WriteModule("range_shadow_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        yield candidate.with({ end: 4 });
                    }
                },
            };
        })");

    auto phrase = PhraseWithVertices("你好吗", 0, 3, {0, 2, 3});
    auto source = New<FifoTranslation>();
    source->Append(phrase);
    Context* context = engine_->context();
    context->set_input("abcd");
    context->composition().clear();
    context->composition().AddSegment(Segment(0, 3));

    JsFilter filter(TicketFor("range_shadow_filter"), host_);
    ASSERT_TRUE(filter.AppliesToSegment(&context->composition().back()));
    CandidateList candidates;
    an<Translation> result = filter.Apply(std::move(source), &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    const an<Candidate> rewritten = result->Peek();
    EXPECT_EQ(rewritten->text(), "你好吗");
    EXPECT_EQ(rewritten->start(), 0u);
    EXPECT_EQ(rewritten->end(), 4u);
    EXPECT_EQ(rewritten->type(), "phrase");
    const an<Candidate> genuine = Candidate::GetGenuineCandidate(rewritten);
    EXPECT_EQ(genuine.get(), static_cast<Candidate*>(phrase.get()));
    EXPECT_EQ(genuine->start(), 0u);
    EXPECT_EQ(genuine->end(), 3u);
}

TEST_F(GearTest, WithRangeReportsOuterAndGenuineSyllables) {
    WriteModule("range_syllable_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        const rewritten = candidate.with({ end: 4 });
                        yield {
                            text: JSON.stringify({
                                outer: rewritten.syllables,
                                genuine: rewritten.genuine.syllables,
                                start: rewritten.start,
                                end: rewritten.end,
                                jsonEnd: rewritten.toJSON().end,
                            }),
                        };
                    }
                },
            };
        })");

    auto phrase = PhraseWithVertices("你好吗", 0, 3, {0, 2, 3});
    auto source = New<FifoTranslation>();
    source->Append(phrase);
    Context* context = engine_->context();
    context->set_input("abcd");
    context->composition().clear();
    context->composition().AddSegment(Segment(0, 3));

    JsFilter filter(TicketFor("range_syllable_filter"), host_);
    ASSERT_TRUE(filter.AppliesToSegment(&context->composition().back()));
    CandidateList candidates;
    an<Translation> result = filter.Apply(std::move(source), &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(
        result->Peek()->text(),
        R"({"outer":[{"start":0,"end":2},{"start":2,"end":3},{"start":3,"end":4}],"genuine":[{"start":0,"end":2},{"start":2,"end":3}],"start":0,"end":4,"jsonEnd":4})");
}

TEST_F(GearTest, WithRangeSupportsPartialAndChainedOverrides) {
    WriteModule("range_chain_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        const first = candidate.with({ start: 1 });
                        const second = first.with({ end: 4 });
                        yield {
                            text: `${second.start}-${second.end}/` +
                                `${second.genuine.end}/` +
                                `${JSON.stringify(second.genuine.syllables)}/` +
                                `${JSON.stringify(second.syllables)}`,
                        };
                    }
                },
            };
        })");

    auto source = ThreeCandidates();
    Context* context = engine_->context();
    context->set_input("abcd");
    context->composition().clear();
    context->composition().AddSegment(Segment(0, 4));

    JsFilter filter(TicketFor("range_chain_filter"), host_);
    ASSERT_TRUE(filter.AppliesToSegment(&context->composition().back()));
    CandidateList candidates;
    an<Translation> result = filter.Apply(std::move(source), &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(),
              R"(1-4/3/[{"start":0,"end":3}]/[{"start":1,"end":4}])");
}

TEST_F(GearTest, WithRangeRejectsInvalidIndices) {
    WriteModule("range_validation_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    const [candidate] = [...translation];
                    const attempts = [
                        ["non-number", () => candidate.with({ start: "1" })],
                        ["negative", () => candidate.with({ start: -1 })],
                        ["fractional", () => candidate.with({ end: 1.5 })],
                        ["past input", () => candidate.with({ end: 4 })],
                        ["inverted", () => candidate.with({ start: 2, end: 1 })],
                    ];
                    const results = attempts.map(([name, attempt]) => {
                        try {
                            attempt();
                            return `${name}:accepted`;
                        } catch (error) {
                            return `${name}:${error.message}`;
                        }
                    });
                    yield { text: results.join("|") };
                },
            };
        })");

    JsFilter filter(TicketFor("range_validation_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{
                  "non-number:start must be a number|"
                  "negative:start must be an integer within the input|"
                  "fractional:end must be an integer within the input|"
                  "past input:end must be an integer within the input|"
                  "inverted:candidate end must not come before its start"}));
}

TEST_F(GearTest, WithRangeRejectsSplittingASurrogatePair) {
    WriteModule("surrogate_range_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        try {
                            yield candidate.with({ end: 1 });
                        } catch (error) {
                            yield { text: error.message };
                        }
                    }
                },
            };
        })");

    Context* context = engine_->context();
    context->set_input(
        "\xf0\x9f\x98\x80"
        "a");
    context->composition().clear();
    context->composition().AddSegment(Segment(0, 5));
    JsFilter filter(TicketFor("surrogate_range_filter"), host_);
    ASSERT_TRUE(filter.AppliesToSegment(&context->composition().back()));
    CandidateList candidates;
    an<Translation> result = filter.Apply(ThreeCandidates(), &candidates);
    ASSERT_TRUE(result);
    EXPECT_EQ(Texts(std::move(result)),
              std::vector<std::string>(
                  3, "end must be on a character boundary in the input"));
}

TEST_F(GearTest, WithRangeKeepsAZeroLengthSyllableSpan) {
    WriteModule("zero_range_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        const rewritten = candidate.with({ start: 1, end: 1 });
                        yield { text: JSON.stringify(rewritten.syllables) };
                    }
                },
            };
        })");

    JsFilter filter(TicketFor("zero_range_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              std::vector<std::string>(3, "[{\"start\":1,\"end\":1}]"));
}

TEST_F(GearTest, WithRangeExtendsSelectionToSegmentEnd) {
    WriteModule("extend_to_segment_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        yield candidate.with({ end: 4 });
                    }
                },
            };
        })");

    auto phrase = PhraseWithVertices("你好吗", 0, 3, {0, 2, 3});
    auto source = New<FifoTranslation>();
    source->Append(phrase);
    Context* context = engine_->context();
    context->set_input("abcd");
    context->composition().clear();
    context->composition().AddSegment(Segment(0, 4));

    JsFilter filter(TicketFor("extend_to_segment_filter"), host_);
    ASSERT_TRUE(filter.AppliesToSegment(&context->composition().back()));
    CandidateList candidates;
    an<Translation> result = filter.Apply(std::move(source), &candidates);
    ASSERT_TRUE(result);
    Segment& segment = context->composition().back();
    segment.menu = New<Menu>();
    segment.menu->AddTranslation(result);
    ASSERT_TRUE(context->Select(0));

    const Segment& confirmed = context->composition().front();
    EXPECT_EQ(confirmed.status, Segment::kConfirmed);
    EXPECT_EQ(confirmed.start, 0u);
    EXPECT_EQ(confirmed.end, 4u);
    ASSERT_TRUE(confirmed.GetSelectedCandidate());
    EXPECT_EQ(
        Candidate::GetGenuineCandidate(confirmed.GetSelectedCandidate()).get(),
        static_cast<Candidate*>(phrase.get()));
    EXPECT_EQ(context->GetCommitText(), "你好吗");
}

TEST_F(GearTest, WithCanRelabelAndKeepsWhereItCameFrom) {
    WriteModule("relabelling_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        yield candidate.with({ type: "hint" });
                    }
                },
            };
        })");
    JsFilter filter(TicketFor("relabelling_filter"), host_);
    an<Translation> result =
        RunFilter(engine_.get(), filter, ThreeCandidates());
    for (const char* text : {"a", "b", "c"}) {
        ASSERT_TRUE(result->Peek());
        EXPECT_EQ(result->Peek()->text(), text);
        // The candidate rime sees is relabelled, the way its own simplifier
        // relabels, but the type it came from is still there.
        EXPECT_EQ(result->Peek()->type(), "hint");
        EXPECT_EQ(Candidate::GetGenuineCandidate(result->Peek())->type(),
                  "abc");
        result->Next();
    }
    EXPECT_FALSE(result->Peek());
}

TEST_F(GearTest, SourceIsTheOriginalTypeBehindARelabel) {
    WriteModule("source_reader", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        const relabelled = candidate.with({ type: "completion" });
                        yield {
                            text: `${relabelled.type}/${relabelled.source}`,
                        };
                    }
                },
            };
        })");
    JsFilter filter(TicketFor("source_reader"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"completion/abc", "completion/abc",
                                        "completion/abc"}));
}

TEST_F(GearTest, AssigningToAViewFieldThrows) {
    WriteModule("assigning_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    const [candidate] = [...translation];
                    let threw = false;
                    try {
                        candidate.comment = "x";
                    } catch (error) {
                        threw = true;
                    }
                    yield { text: threw ? "threw" : "accepted" };
                },
            };
        })");
    JsFilter filter(TicketFor("assigning_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"threw"}));
}

TEST_F(GearTest, ViewFromAnEarlierRoundIsNotLive) {
    WriteModule("hoarding_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    if (!globalThis.saved) {
                        const [candidate] = [...translation];
                        globalThis.saved = candidate;
                        yield candidate;
                        return;
                    }
                    yield globalThis.saved;
                },
            };
        })");
    {
        JsFilter filter(TicketFor("hoarding_filter"), host_);
        EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
                  (std::vector<std::string>{"a"}));
    }
    JsFilter filter(TicketFor("hoarding_filter"), host_);
    EXPECT_EQ(Texts(RunFilter(engine_.get(), filter, ThreeCandidates())),
              (std::vector<std::string>{"a", "b", "c"}));
    EXPECT_TRUE(LogHas("no longer live"));
}

TEST_F(GearTest, ConfigValuesComeBackAsData) {
    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("shapes/text", "plain"));
    ASSERT_TRUE(config->SetString("shapes/empty", ""));
    auto list = New<ConfigList>();
    list->Append(New<ConfigValue>(1));
    list->Append(New<ConfigValue>(2));
    ASSERT_TRUE(config->SetItem("shapes/list", list));
    ASSERT_TRUE(config->SetItem("shapes/number", New<ConfigValue>(7)));
    auto nested = New<ConfigMap>();
    nested->Set("enabled", New<ConfigValue>(true));
    nested->Set("count", New<ConfigValue>(3));
    auto map = New<ConfigMap>();
    map->Set("nested", nested);
    map->Set("items", list);
    ASSERT_TRUE(config->SetItem("shapes/map", map));
    auto binding = New<ConfigMap>();
    binding->Set("accept", New<ConfigValue>("Control+p"));
    auto bindings = New<ConfigList>();
    bindings->Append(binding);
    ASSERT_TRUE(config->SetItem("shapes/bindings", bindings));

    WriteModule("config_reader", R"(
        export function create({ engine }) {
            const config = engine.schema.config;
            return {
                *translate() {
                    const list = config.get("shapes/list");
                    const map = config.get("shapes/map");
                    const ok =
                        Array.isArray(list) && list[0] === 1 && list[1] === 2 &&
                        config.get("shapes/text") === "plain" &&
                        config.get("shapes/number") === 7 &&
                        config.get("shapes/absent") === undefined &&
                        config.get("shapes/empty") === null &&
                        map.nested.enabled === true &&
                        map.nested.count === 3 &&
                        map.items[1] === 2 &&
                        config.get("shapes/bindings")[0].accept ===
                            "Control+p";
                    yield { text: String(ok) };
                },
            };
        })");
    JsTranslator translator(TicketFor("config_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true"}));
}

TEST_F(GearTest, ContextReadsTheComposition) {
    engine_->context()->PushInput("abc");
    WriteModule("state_reader", R"(
        export function create({ engine }) {
            return {
                *translate() {
                    const { context } = engine;
                    const segment = context.segment;
                    yield {
                        text: [
                            context.input,
                            context.caretPos,
                            segment.start,
                            segment.end,
                            segment.length,
                        ].join(":"),
                    };
                },
            };
        })");
    JsTranslator translator(TicketFor("state_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("abc", Segment(0, 3))),
              (std::vector<std::string>{"abc:3:0:3:3"}));
}

TEST_F(GearTest, CompositionViewReadsTheSegmentation) {
    Context* context = engine_->context();
    context->set_input("abc");
    Segment first(0, 1);
    first.status = Segment::kSelected;
    context->composition().push_back(first);
    Segment second(1, 3);
    second.status = Segment::kGuess;
    context->composition().push_back(second);

    WriteModule("composition_reader", R"(
        export function create({ engine }) {
            return {
                *translate() {
                    const composition = engine.context.composition;
                    const back = composition.back;
                    const readOnly = Object.isFrozen(composition);
                    yield {
                        text: [
                            composition.empty,
                            composition.segments.length,
                            back.start,
                            back.end,
                            engine.context.confirmedPos,
                            composition.currentStart,
                            composition.currentEnd,
                            Object.keys(composition).length,
                            readOnly,
                        ].join(":"),
                    };
                },
            };
        })");
    JsTranslator translator(TicketFor("composition_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 3))),
              (std::vector<std::string>{"false:2:1:3:1:1:3:0:true"}));
}

TEST_F(GearTest, CompositionOwnsHasFinishedComposition) {
    Context* context = engine_->context();
    context->set_input("ab");
    Segment first(0, 1);
    first.status = Segment::kSelected;
    context->composition().push_back(first);

    WriteModule("finished_reader", R"(
        export function create({ engine }) {
            return {
                translate() {
                    const composition = engine.context.composition;
                    return [{ text: String(composition.hasFinishedComposition()) }];
                },
            };
        })");
    JsTranslator translator(TicketFor("finished_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true"}));

    Segment tail(1, 2);
    tail.status = Segment::kGuess;
    context->composition().push_back(tail);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"false"}));

    // The trailing zero-length segment stands for raw input, not a choice.
    Segment raw(2, 2);
    raw.status = Segment::kGuess;
    context->composition().push_back(raw);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"false"}));

    context->composition()[1].status = Segment::kSelected;
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true"}));
}

TEST_F(GearTest, ConfirmedPosEndsAtTheLastAcceptedSegment) {
    Context* context = engine_->context();
    context->set_input("abc");
    Segment first(0, 1);
    first.status = Segment::kSelected;
    context->composition().push_back(first);
    Segment second(1, 2);
    second.status = Segment::kGuess;
    context->composition().push_back(second);
    Segment third(2, 3);
    third.status = Segment::kConfirmed;
    context->composition().push_back(third);

    WriteModule("confirmed_pos_reader", R"(
        export function create({ engine }) {
            return {
                *translate() {
                    yield { text: String(engine.context.confirmedPos) };
                },
            };
        })");
    JsTranslator translator(TicketFor("confirmed_pos_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"3"}));

    // A guess after the accepted prefix does not move it.
    Segment tail(3, 4);
    tail.status = Segment::kGuess;
    context->composition().push_back(tail);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"3"}));
}

TEST_F(GearTest, ConfigPathsNameAListEntryTheWayRimeDoes) {
    Config* config = engine_->schema()->config();
    auto bindings = New<ConfigList>();
    auto binding = New<ConfigMap>();
    binding->Set("accept", New<ConfigValue>("Control+p"));
    bindings->Append(binding);
    ASSERT_TRUE(config->SetItem("shapes/bindings", bindings));

    WriteModule("path_reader", R"(
        export function create({ engine }) {
            const config = engine.schema.config;
            return {
                *translate() {
                    // rime's own getters only take "@0"; get() takes either.
                    const ok =
                        config.getString("shapes/bindings/@0/accept") ===
                            "Control+p" &&
                        config.get("shapes/bindings/@0/accept") ===
                            "Control+p" &&
                        config.get("shapes/bindings/0/accept") === "Control+p" &&
                        config.get("shapes/bindings/0").accept === "Control+p";
                    yield { text: String(ok) };
                },
            };
        })");
    JsTranslator translator(TicketFor("path_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true"}));
}

TEST_F(GearTest, ParseKeyUsesRimeKeyNames) {
    WriteModule("key_name_reader", R"(
        import { parseKey } from "rime";
        export function create() {
            return {
                *translate() {
                    const grave = parseKey("grave");
                    const backtick = parseKey("`");
                    const space = parseKey("space");
                    const chord = parseKey("Control+j");
                    const ok =
                        grave !== null && backtick !== null &&
                        grave.keycode === backtick.keycode &&
                        grave.repr === "grave" &&
                        space.keycode === 0x20 &&
                        chord.ctrl === true && chord.repr === "Control+j" &&
                        parseKey("no such key") === null;
                    yield { text: String(ok) };
                },
            };
        })");
    JsTranslator translator(TicketFor("key_name_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true"}));
}

TEST_F(GearTest, ParseSequenceUsesRimeSyntax) {
    WriteModule("key_sequence_reader", R"(
        import { parseSequence } from "rime";
        export function create() {
            return {
                *translate() {
                    const keys = parseSequence("ab{space}");
                    const chord = parseSequence("{Control+j}");
                    const named = parseSequence("{Up}{Home}");
                    const ok =
                        keys !== null && keys.length === 3 &&
                        keys[0].repr === "a" && keys[2].keycode === 0x20 &&
                        chord !== null && chord.length === 1 &&
                        chord[0].ctrl === true && chord[0].repr === "Control+j" &&
                        named !== null && named.length === 2 &&
                        named[0].repr === "Up" && named[1].repr === "Home" &&
                        parseSequence("{no such key}") === null;
                    yield { text: String(ok) };
                },
            };
        })");
    JsTranslator translator(TicketFor("key_sequence_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true"}));
}

TEST_F(GearTest, CommitHistoryIsACopy) {
    engine_->ProcessKey(KeyEvent("a"));
    WriteModule("history_reader", R"(
        export function create({ engine }) {
            return {
                *translate() {
                    const history = engine.context.commitHistory;
                    const last = history[history.length - 1];
                    history.push({ type: "fake", text: "fake" });
                    yield {
                        text: [
                            last.type,
                            last.text,
                            history.length ===
                                engine.context.commitHistory.length + 1,
                        ].join(":"),
                    };
                },
            };
        })");
    JsTranslator translator(TicketFor("history_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"thru:a:true"}));
}

TEST_F(GearTest, SegmentViewWritesThrough) {
    WriteModule("tagging_filter", R"(
        export function create({ engine }) {
            return {
                filter(translation) {
                    engine.context.segment.addTag("lively");
                    return translation;
                },
            };
        })");
    JsFilter filter(TicketFor("tagging_filter"), host_);
    Segment segment(0, 3);
    ASSERT_TRUE(filter.AppliesToSegment(&segment));
    CandidateList candidates;
    filter.Apply(ThreeCandidates(), &candidates);
    EXPECT_TRUE(segment.HasTag("lively"));
}

TEST_F(GearTest, IdentityComesFromTheResolvedPath) {
    const char* source = R"(
        export function create({ engine, name }) {
            const label = engine.schema.config.getString(`${name}/label`);
            return {
                *translate() {
                    yield { text: `${name}:${label}` };
                },
            };
        })";
    WriteModule("marked_translator", source);
    WriteModule("sub/marked_translator", source);
    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("marked_translator/label", "A"));
    ASSERT_TRUE(config->SetString("sub/marked_translator/label", "B"));

    struct Case {
        const char* specifier;
        const char* identity;
        const char* label;
    };
    for (const Case& item :
         {Case{"./marked_translator.js", "marked_translator", "A"},
          Case{"sub/marked_translator", "sub/marked_translator", "B"}}) {
        JsTranslator translator(TicketFor(item.specifier), host_);
        an<Translation> translation = translator.Query("x", Segment(0, 1));
        ASSERT_TRUE(translation) << item.specifier;
        ASSERT_TRUE(translation->Peek()) << item.specifier;
        EXPECT_EQ(translation->Peek()->text(),
                  std::string(item.identity) + ":" + item.label);
        EXPECT_EQ(translation->Peek()->type(), item.identity);
    }
}

TEST_F(GearTest, BareNameResolvesInTheSchemaDirectory) {
    WriteModule("scoped_translator", R"(
        export function create() {
            return { *translate() { yield { text: "flat" }; } };
        })");
    WriteModule(".default/scoped_translator", R"(
        export function create({ name, namespace }) {
            return {
                *translate() {
                    yield { text: `${name}|${namespace}` };
                },
            };
        })");

    // The schema directory wins over the flat file; the identity and the
    // default namespace carry the schema id.
    JsTranslator translator(TicketFor("scoped_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    EXPECT_EQ(Texts(translation),
              (std::vector<std::string>{
                  ".default/scoped_translator|.default/scoped_translator"}));
}

TEST_F(GearTest, ExplicitPathCanReachAnotherSchemaDirectory) {
    WriteModule("other/scoped_translator", R"(
        export function create({ name, namespace }) {
            return {
                *translate() {
                    yield { text: `${name}|${namespace}` };
                },
            };
        })");

    // A specifier with a separator is a path from the js root, not a name in
    // the current schema's directory.
    JsTranslator translator(TicketFor("other/scoped_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    EXPECT_EQ(Texts(translation),
              (std::vector<std::string>{
                  "other/scoped_translator|other/scoped_translator"}));
}

TEST_F(GearTest, AliasReplacesTheDefaultConfigNamespace) {
    WriteModule(".default/aliased_translator", R"(
        export function create({ name, namespace }) {
            return {
                *translate() {
                    yield { text: `${name}|${namespace}` };
                },
            };
        })");

    JsTranslator translator(TicketFor("aliased_translator@luna_alias"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    EXPECT_EQ(
        Texts(translation),
        (std::vector<std::string>{".default/aliased_translator|luna_alias"}));
}

TEST_F(GearTest, AliasNamesTheFilterTagsSection) {
    WriteModule(".default/tagged_filter", R"(
        export function create() { return {}; })");
    auto tags = New<ConfigList>();
    tags->Append(New<ConfigValue>("radical"));
    ASSERT_TRUE(engine_->schema()->config()->SetItem("luna_alias/tags", tags));

    JsFilter filter(TicketFor("tagged_filter@luna_alias"), host_);
    Segment radical(0, 1);
    radical.tags.insert("radical");
    EXPECT_TRUE(filter.AppliesToSegment(&radical));
    Segment plain(0, 1);
    plain.tags.insert("plain");
    EXPECT_FALSE(filter.AppliesToSegment(&plain));
}

TEST_F(GearTest, SchemaScopeOutranksTheUserRoot) {
    const auto user = directory_ / "user";
    const auto shared = directory_ / "shared";
    WriteFile(user / "js" / "scoped_translator.js", R"(
        export function create() {
            return { *translate() { yield { text: "user flat" }; } };
        })");
    WriteFile(shared / "js" / ".default" / "scoped_translator.js", R"(
        export function create() {
            return { *translate() { yield { text: "shared scoped" }; } };
        })");
    host_->runtime()->SetSearchPaths({user / "js", shared / "js"});

    // Scope is decided before the root: a shared schema file beats a user flat
    // file, because replacing it at the flat scope would change its identity.
    JsTranslator translator(TicketFor("scoped_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    EXPECT_EQ(Texts(translation), (std::vector<std::string>{"shared scoped"}));
}

TEST_F(GearTest, UserFileOverridesTheSharedFileAtTheSameScope) {
    const auto user = directory_ / "user";
    const auto shared = directory_ / "shared";
    WriteFile(user / "js" / ".default" / "scoped_translator.js", R"(
        export function create() {
            return { *translate() { yield { text: "user scoped" }; } };
        })");
    WriteFile(shared / "js" / ".default" / "scoped_translator.js", R"(
        export function create() {
            return { *translate() { yield { text: "shared scoped" }; } };
        })");
    host_->runtime()->SetSearchPaths({user / "js", shared / "js"});

    JsTranslator translator(TicketFor("scoped_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    EXPECT_EQ(Texts(translation), (std::vector<std::string>{"user scoped"}));
}

TEST_F(GearTest, LeadingStarIsNotACompatibilityPrefix) {
    WriteModule("star_translator", R"(
        export function create() {
            return { *translate() { yield { text: "loaded" }; } };
        })");

    // Lua's '*' selected require in Lua; here it is part of the name, so the
    // component does not resolve and no compatibility warning is emitted.
    JsTranslator translator(TicketFor("*star_translator"), host_);
    EXPECT_FALSE(translator.Query("x", Segment(0, 1)));
    EXPECT_FALSE(LogHas("ignoring the '*'"));
}

TEST_F(GearTest, SubscriptionsDieWithTheComponent) {
    WriteModule("commit_subscriber", R"(
        export function create({ engine }) {
            engine.context.on("commit", () => {
                globalThis.hits = (globalThis.hits ?? 0) + 1;
            });
            return {};
        })");
    WriteModule("hit_counter", R"(
        export function create() {
            return {
                *translate() {
                    yield { text: String(globalThis.hits ?? 0) };
                },
            };
        })");
    {
        JsProcessor processor(TicketFor("commit_subscriber"), host_);
        engine_->context()->PushInput("a");
        ASSERT_TRUE(engine_->context()->Commit());
    }
    engine_->context()->PushInput("b");
    ASSERT_TRUE(engine_->context()->Commit());

    JsTranslator translator(TicketFor("hit_counter"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"1"}));
}

TEST_F(GearTest, TranslatorCanSubscribeWhileItRuns) {
    WriteModule("late_subscriber", R"(
        export function create({ engine }) {
            const { context } = engine;
            return {
                *translate() {
                    yield { text: "first" };
                    context.on("optionUpdate",
                               (name) => context.setProperty("seen", name));
                    yield { text: "second" };
                },
            };
        })");
    JsTranslator translator(TicketFor("late_subscriber"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "first");

    // The body only reaches on() when the second candidate is pulled.
    ASSERT_TRUE(translation->Next());
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "second");

    engine_->context()->set_option("late_option", true);
    EXPECT_EQ(engine_->context()->get_property("seen"), "late_option");
}

TEST_F(GearTest, AKeptSubscriptionStopsWithItsComponent) {
    // Module state is process-wide, so the counter outlives the component that
    // subscribes; the subscription itself must still stop with it.
    WriteModule("subscription_counter", R"(
export const counter = { hits: 0 };
)");
    WriteModule("kept_subscriber", R"(
import { counter } from "./subscription_counter.js";
export function create({ engine }) {
    counter.subscription = engine.context.on("optionUpdate", () => {
        counter.hits += 1;
    });
    return {};
}
)");
    WriteModule("hit_reader", R"(
import { counter } from "./subscription_counter.js";
export function create() {
    return {
        *translate() {
            yield { text: String(counter.hits) };
        },
    };
}
)");
    {
        JsProcessor processor(TicketFor("kept_subscriber"), host_);
        engine_->context()->set_option("first", true);
    }
    engine_->context()->set_option("second", true);

    JsTranslator reader(TicketFor("hit_reader"), host_);
    EXPECT_EQ(Texts(reader.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"1"}));
}

TEST_F(GearTest, SubscriptionCallbackErrorsAreContained) {
    WriteModule("throwing_subscriber", R"(
        export function create({ engine }) {
            engine.context.on("commit", () => {
                throw new Error("callback boom");
            });
            return {};
        })");
    WriteModule("after_subscriber", R"(
        export function create() {
            return { *translate() { yield { text: "ok" }; } };
        })");
    {
        JsProcessor processor(TicketFor("throwing_subscriber"), host_);
        engine_->context()->PushInput("a");
        engine_->context()->Commit();
    }
    JsTranslator translator(TicketFor("after_subscriber"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"ok"}));
    EXPECT_TRUE(LogHas("commit callback failed"));
}

TEST_F(GearTest, HandleKeptPastTheComponentIsRefused) {
    WriteModule("hoarding_component", R"(
        export function create({ engine }) {
            globalThis.engine = engine;
            return {};
        })");
    WriteModule("late_caller", R"(
        export function create({ engine }) {
            return {
                *translate() {
                    let message = "";
                    try {
                        globalThis.engine.commitText("late");
                    } catch (error) {
                        message = error.message;
                    }
                    yield { text: message.includes("no longer live") ? "refused" : message };
                },
            };
        })");
    {
        JsTranslator old(TicketFor("hoarding_component"), host_);
    }
    JsTranslator translator(TicketFor("late_caller"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"refused"}));
}

TEST_F(GearTest, StoreKeptPastTheComponentIsRefused) {
    WriteModule("store_hoarder", R"(
        import { store } from "rime";
        export function create() {
            globalThis.keptStore = store("lease_test");
            return {};
        })");
    WriteModule("store_caller", R"(
        export function create() {
            return {
                *translate() {
                    let message = "";
                    try {
                        globalThis.keptStore.get("key");
                    } catch (error) {
                        message = error.message;
                    }
                    yield { text: message.includes("no longer live") ? "refused" : message };
                },
            };
        })");
    {
        JsTranslator old(TicketFor("store_hoarder"), host_);
    }
    JsTranslator translator(TicketFor("store_caller"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"refused"}));
}

TEST_F(GearTest, ComponentDataKeptPastTheComponentIsRefused) {
    WriteModule("component_data_hoarder", R"(
        import { componentData } from "rime";
        export function create({ engine }) {
            globalThis.keptComponentData =
                componentData(engine, { name: "lease_data" });
            return {};
        })");
    WriteModule("component_data_caller", R"(
        export function create() {
            return {
                *translate() {
                    let message = "";
                    try {
                        globalThis.keptComponentData.list();
                    } catch (error) {
                        message = error.message;
                    }
                    yield { text: message.includes("no longer live") ? "refused" : message };
                },
            };
        })");
    {
        JsTranslator old(TicketFor("component_data_hoarder"), host_);
    }
    JsTranslator translator(TicketFor("component_data_caller"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"refused"}));
}

TEST_F(GearTest, ComponentDataRoundTripsTextBytesAndLists) {
    WriteModule("component_data_roundtrip", R"(
        import { componentData } from "rime";
        export function create({ engine }) {
            return {
                *translate() {
                    const data = componentData(engine, { name: "roundtrip_data" });
                    data.writeText("nested/notes.txt", "你好\n");
                    data.writeBytes("blob.bin", new Uint8Array([0, 255, 1, 128]));
                    data.writeBytes("buffer.bin", new Uint8Array([7, 8]).buffer);
                    const text = data.readText("nested/notes.txt");
                    const copy = data.readBytes("blob.bin");
                    copy[0] = 9;
                    const bytes = Array.from(data.readBytes("blob.bin"));
                    const arrayBufferBytes =
                        Array.from(data.readBytes("buffer.bin"));
                    const listed = data.list().join(",");
                    const prefixed = data.list("nested/").join(",");
                    const exists = `${data.exists("nested/notes.txt")}/` +
                        `${data.exists("nested/missing")}`;
                    const missing = `${data.readText("missing")}/` +
                        `${data.readBytes("missing")}`;
                    const removed = data.remove("nested/notes.txt");
                    const removedAgain = data.remove("nested/notes.txt");
                    yield {
                        text: `${text === "你好\n"}/${bytes.join(":")}/` +
                            `${arrayBufferBytes.join(":")}/${listed}/` +
                            `${prefixed}/${exists}/${missing}/` +
                            `${removed}/${removedAgain}/` +
                            `${data.list().join(",")}`,
                    };
                },
            };
        })");
    JsTranslator translator(TicketFor("component_data_roundtrip"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{
                  "true/0:255:1:128/7:8/blob.bin,buffer.bin,nested/notes.txt/"
                  "nested/notes.txt/true/false/null/null/true/false/"
                  "blob.bin,buffer.bin"}));
}

TEST_F(GearTest, ComponentDataSeparatesScopesAndRejectsEscapes) {
    WriteModule("component_data_scopes", R"(
        import { componentData } from "rime";
        export function create({ engine }) {
            return {
                *translate() {
                    const schema = componentData(engine, {
                        name: "scope_data",
                        scope: "schema",
                    });
                    const user = componentData(engine, {
                        name: "scope_data",
                        scope: "user",
                    });
                    schema.writeText("same.txt", "schema");
                    user.writeText("same.txt", "user");
                    const separated = `${schema.readText("same.txt")}/` +
                        `${user.readText("same.txt")}`;

                    let traversal = false;
                    try { schema.readText("../escape.txt"); } catch { traversal = true; }
                    let absolute = false;
                    try { schema.readText("/escape.txt"); } catch { absolute = true; }
                    let backslash = false;
                    try { schema.readText("a\\\\b.txt"); } catch { backslash = true; }
                    let temporary = false;
                    try { schema.readText(".tmp/file.txt"); } catch { temporary = true; }
                    let badName = false;
                    try {
                        componentData(engine, { name: "bad/name" });
                    } catch { badName = true; }
                    let badScope = false;
                    try {
                        componentData(engine, { name: "scope_data", scope: "other" });
                    } catch { badScope = true; }

                    schema.writeBytes("bad.utf8", new Uint8Array([255, 254]));
                    let invalidUtf8 = false;
                    try { schema.readText("bad.utf8"); } catch { invalidUtf8 = true; }
                    const raw = Array.from(schema.readBytes("bad.utf8")).join(":");

                    schema.writeText("keep.txt", "old");
                    let badBytes = false;
                    try { schema.writeBytes("keep.txt", new Uint16Array(1)); }
                    catch { badBytes = true; }
                    const kept = schema.readText("keep.txt");
                    schema.writeText("keep.txt", "new");

                    yield {
                        text: `${separated}/${traversal}/${absolute}/${backslash}/` +
                            `${temporary}/${badName}/${badScope}/${invalidUtf8}/${raw}/` +
                            `${badBytes}/${kept}/${schema.readText("keep.txt")}`,
                    };
                },
            };
        })");
    JsTranslator translator(TicketFor("component_data_scopes"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{
                  "schema/user/true/true/true/true/true/true/true/255:254/"
                  "true/old/new"}));
}

TEST_F(GearTest, ComponentDataRejectsSymlinksIntoAnotherComponent) {
    const std::filesystem::path user_data =
        Service::instance().deployer().user_data_dir;
    const std::filesystem::path root = user_data / "js-data" / "user";
    const std::filesystem::path victim = root / "victim_data";
    const std::filesystem::path attacker = root / "attacker_data";
    std::error_code error;
    std::filesystem::remove_all(attacker, error);
    std::filesystem::remove_all(victim, error);
    std::filesystem::create_directories(victim, error);
    ASSERT_FALSE(error) << error.message();
    WriteFile(victim / "secret.txt", "secret");
    std::filesystem::create_directories(attacker, error);
    ASSERT_FALSE(error) << error.message();
    std::filesystem::create_symlink(victim / "secret.txt",
                                    attacker / "secret.txt", error);
    if (error) {
        GTEST_SKIP() << "symlinks unavailable: " << error.message();
    }
    WriteModule("component_data_symlink_probe", R"(
        import { componentData } from "rime";
        export function create({ engine }) {
            const data = componentData(engine, {
                name: "attacker_data",
                scope: "user",
            });
            return {
                *translate() {
                    let refused = false;
                    try { data.readText("secret.txt"); }
                    catch (error) {
                        refused = String(error.message).includes(
                            "inside the component data directory");
                    }
                    yield { text: String(refused) };
                },
            };
        })");

    JsTranslator translator(TicketFor("component_data_symlink_probe"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true"}));
    std::filesystem::remove_all(attacker, error);
    std::filesystem::remove_all(victim, error);
}

TEST_F(GearTest, ComponentDataRejectsSymlinkedComponentDirectory) {
    const std::filesystem::path user_data =
        Service::instance().deployer().user_data_dir;
    const std::filesystem::path root = user_data / "js-data" / "user";
    const std::filesystem::path victim = root / "victim_linked_data";
    const std::filesystem::path linked = root / "linked_data";
    std::error_code error;
    std::filesystem::remove_all(linked, error);
    std::filesystem::remove_all(victim, error);
    std::filesystem::create_directories(victim, error);
    ASSERT_FALSE(error) << error.message();
    WriteFile(victim / "secret.txt", "secret");
    std::filesystem::create_directory_symlink(victim, linked, error);
    if (error) {
        GTEST_SKIP() << "symlinks unavailable: " << error.message();
    }
    WriteModule("component_data_directory_symlink_probe", R"(
        import { componentData } from "rime";
        export function create({ engine }) {
            const data = componentData(engine, {
                name: "linked_data",
                scope: "user",
            });
            return {
                *translate() {
                    let refused = false;
                    try { data.readText("secret.txt"); }
                    catch (error) {
                        refused = String(error.message).includes(
                            "outside its boundary");
                    }
                    yield { text: String(refused) };
                },
            };
        })");

    JsTranslator translator(TicketFor("component_data_directory_symlink_probe"),
                            host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true"}));
    std::filesystem::remove_all(linked, error);
    std::filesystem::remove_all(victim, error);
}

TEST_F(GearTest, GetCandidateAtReadsTheMenu) {
    WriteModule("menu_reader", R"(
export function create({ engine }) {
    const { context } = engine;
    return {
        *translate() {
            const segment = context.composition.segments[0];
            const first = segment.getCandidateAt(0);
            const second = segment.getCandidateAt(1);
            const missing = segment.getCandidateAt(9);
            yield { text: `${first.text}/${second.text}/${missing}` };
        },
    };
}
)");
    Context* context = engine_->context();
    context->set_input("a");
    Segment segment(0, 1);
    segment.status = Segment::kGuess;
    segment.menu = New<Menu>();
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 1, "a"));
    source->Append(New<SimpleCandidate>("abc", 0, 1, "b"));
    segment.menu->AddTranslation(source);
    ASSERT_TRUE(context->composition().AddSegment(segment));

    JsTranslator translator(TicketFor("menu_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("a", Segment(0, 1))),
              (std::vector<std::string>{"a/b/null"}));
}

TEST_F(GearTest, SegmentSelectedCandidateReadsTheCompositionMenu) {
    WriteModule("selected_reader", R"(
export function create({ engine }) {
    const { context } = engine;
    return {
        *translate() {
            const segments = context.composition.segments;
            const picked = segments[0].selectedCandidate;
            const empty = segments[1].selectedCandidate;
            const beyond = segments[2].selectedCandidate;
            yield {
                text: `${picked.text}/${picked.preedit}/` +
                    `${picked.start}-${picked.end}/` +
                    `${empty}/${beyond}`,
            };
        },
    };
}
)");
    Context* context = engine_->context();
    context->set_input("abc");

    Segment first(0, 1);
    first.status = Segment::kGuess;
    first.menu = New<Menu>();
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 1, "a"));
    source->Append(New<SimpleCandidate>("abc", 0, 1, "b", "", "bi"));
    first.menu->AddTranslation(source);
    first.selected_index = 1;

    Segment empty(1, 2);
    empty.status = Segment::kGuess;

    Segment beyond(2, 3);
    beyond.status = Segment::kGuess;
    beyond.menu = New<Menu>();
    auto only = New<FifoTranslation>();
    only->Append(New<SimpleCandidate>("abc", 2, 3, "c"));
    beyond.menu->AddTranslation(only);
    beyond.selected_index = 5;

    ASSERT_TRUE(context->composition().AddSegment(first));
    ASSERT_TRUE(context->composition().Forward());
    ASSERT_TRUE(context->composition().AddSegment(empty));
    ASSERT_TRUE(context->composition().Forward());
    ASSERT_TRUE(context->composition().AddSegment(beyond));

    JsTranslator translator(TicketFor("selected_reader"), host_);
    EXPECT_EQ(Texts(translator.Query("a", Segment(0, 1))),
              (std::vector<std::string>{"b/bi/0-1/null/null"}));
}

TEST_F(GearTest, HighlightMovesSelectionAndEmitsUpdate) {
    WriteModule("highlight_probe", R"(
export function create({ engine }) {
    const context = engine.context;
    const events = [];
    context.on("update", () => events.push("update"));
    context.on("select", () => events.push("select"));
    return {
        process() {
            const segment = context.composition.back;
            const before = segment.selectedIndex;
            const first = context.highlight(1);
            const same = context.highlight(1);
            const clamped = context.highlight(99);
            const same_clamped = context.highlight(99);
            context.setProperty(
                "result",
                `${before}/${first}/${same}/${clamped}/${same_clamped}/` +
                `${segment.selectedIndex}/${segment.status}/${events.join(",")}`);
            return "noop";
        },
    };
}
)");
    Context* context = engine_->context();
    context->set_input("a");
    Segment segment(0, 1);
    segment.status = Segment::kGuess;
    segment.menu = New<Menu>();
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 1, "a"));
    source->Append(New<SimpleCandidate>("abc", 0, 1, "b"));
    source->Append(New<SimpleCandidate>("abc", 0, 1, "c"));
    segment.menu->AddTranslation(source);
    ASSERT_TRUE(context->composition().AddSegment(segment));

    JsProcessor processor(TicketFor("highlight_probe"), host_);
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("x")), kNoop);
    EXPECT_EQ(context->get_property("result"),
              "0/true/false/true/false/2/guess/update,update");
    EXPECT_EQ(context->composition().back().selected_index, 2u);
    EXPECT_EQ(context->composition().back().status, Segment::kGuess);
}

TEST_F(GearTest, StoreKeepsValuesAcrossComponents) {
    WriteModule("store_writer", R"(
import { store } from "rime";
export function create() {
    return {
        *translate() {
            const values = store("contract_store");
            values.set("word", { text: "remembered", count: 2 });
            values.set("other", [1, null, true]);
            values.delete("other");
            yield { text: `${values.get("word").count}/${values.get("other")}` };
        },
    };
}
)");
    WriteModule("store_reader", R"(
import { store } from "rime";
export function create() {
    return {
        *translate() {
            const values = store("contract_store");
            const entries = values.entries();
            yield {
                text: `${values.get("word").text}/` +
                    `${values.keys().join(",")}/` +
                    `${Object.getPrototypeOf(entries) === null}`,
            };
        },
    };
}
)");
    JsTranslator writer(TicketFor("store_writer"), host_);
    EXPECT_EQ(Texts(writer.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"2/undefined"}));
    JsTranslator reader(TicketFor("store_reader"), host_);
    EXPECT_EQ(Texts(reader.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"remembered/word/true"}));
}

TEST_F(GearTest, StoreRejectsValuesThatAreNotJson) {
    WriteModule("store_strict", R"(
import { store } from "rime";
export function create() {
    return {
        *translate() {
            const values = store("strict_store");
            let functionRejected = false;
            try {
                values.set("function", () => 1);
            } catch {
                functionRejected = true;
            }
            const cycle = {};
            cycle.self = cycle;
            let cycleRejected = false;
            try {
                values.set("cycle", cycle);
            } catch {
                cycleRejected = true;
            }
            yield {
                text: `${functionRejected}/${cycleRejected}/` +
                    `${values.get("function") === undefined}`,
            };
        },
    };
}
)");
    JsTranslator translator(TicketFor("store_strict"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true/true/true"}));
}

TEST_F(GearTest, StoreEntriesArePrototypeFree) {
    WriteModule("store_proto", R"(
import { store } from "rime";
export function create() {
    return {
        *translate() {
            const values = store("proto_store");
            values.set("__proto__", { polluted: true });
            const entries = values.entries();
            yield {
                text: `${Object.getPrototypeOf(entries) === null}/` +
                    `${({}).polluted === undefined}/` +
                    `${entries["__proto__"].polluted}`,
            };
        },
    };
}
)");
    JsTranslator translator(TicketFor("store_proto"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true/true/true"}));
}

TEST_F(GearTest, StoreHandlesOpenedTogetherShareTheData) {
    WriteModule("store_live_writer", R"(
import { store } from "rime";
export function create() {
    const values = store("shared_store");
    return { *translate() { values.set("word", "shared"); yield "written"; } };
}
)");
    WriteModule("store_live_reader", R"(
import { store } from "rime";
export function create() {
    const values = store("shared_store");
    return { *translate() { yield values.get("word") ?? "missing"; } };
}
)");
    JsTranslator writer(TicketFor("store_live_writer"), host_);
    JsTranslator reader(TicketFor("store_live_reader"), host_);
    EXPECT_EQ(Texts(writer.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"written"}));
    EXPECT_EQ(Texts(reader.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"shared"}));
}

TEST_F(GearTest, ComponentsOfOneEngineShareState) {
    WriteModule("sharing_writer", R"(
export function create({ engine }) {
    engine.shared.marker = "seen";
    return { *translate() { yield "writer"; } };
}
)");
    WriteModule("sharing_reader", R"(
export function create({ engine }) {
    const marker = engine.shared.marker;
    return { *translate() { yield String(marker); } };
}
)");
    JsTranslator writer(TicketFor("sharing_writer"), host_);
    JsTranslator reader(TicketFor("sharing_reader"), host_);
    EXPECT_EQ(Texts(writer.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"writer"}));
    EXPECT_EQ(Texts(reader.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"seen"}));
}

TEST_F(GearTest, SharedStateHasNoPrototype) {
    WriteModule("sharing_proto", R"(
export function create({ engine }) {
    engine.shared["__proto__"] = { marker: "value" };
    return {
        *translate() {
            yield {
                text: `${Object.getPrototypeOf(engine.shared) === null}/` +
                    `${engine.shared.marker === undefined}/` +
                    `${engine.shared["__proto__"].marker}`,
            };
        },
    };
}
)");
    JsTranslator translator(TicketFor("sharing_proto"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"true/true/value"}));
}

TEST_F(GearTest, SharedStateGoesAwayWithTheLastComponent) {
    WriteModule("sharing_writer", R"(
export function create({ engine }) {
    engine.shared.marker = "seen";
    return { *translate() { yield "writer"; } };
}
)");
    {
        JsTranslator writer(TicketFor("sharing_writer"), host_);
        EXPECT_EQ(Texts(writer.Query("x", Segment(0, 1))),
                  (std::vector<std::string>{"writer"}));
    }
    WriteModule("sharing_reader", R"(
export function create({ engine }) {
    const marker = engine.shared.marker;
    return { *translate() { yield String(marker ?? "missing"); } };
}
)");
    JsTranslator reader(TicketFor("sharing_reader"), host_);
    EXPECT_EQ(Texts(reader.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"missing"}));
}

TEST_F(GearTest, EnginesDoNotShareState) {
    WriteModule("sharing_writer", R"(
export function create({ engine }) {
    engine.shared.marker = "seen";
    return { *translate() { yield "writer"; } };
}
)");
    WriteModule("sharing_reader", R"(
export function create({ engine }) {
    const marker = engine.shared.marker;
    return { *translate() { yield String(marker ?? "missing"); } };
}
)");
    the<Engine> other(Engine::Create());
    JsTranslator writer(Ticket(engine_.get(), "", "sharing_writer"), host_);
    JsTranslator reader(Ticket(other.get(), "", "sharing_reader"), host_);
    EXPECT_EQ(Texts(writer.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"writer"}));
    EXPECT_EQ(Texts(reader.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"missing"}));
}

TEST_F(GearTest, AFactoryLearnsItsKind) {
    WriteModule("kind_probe", R"(
export function create({ name, kind }) {
    return { *translate() { yield `${name}/${kind}`; } };
}
)");
    JsTranslator translator(TicketFor("kind_probe"), host_);
    EXPECT_EQ(Texts(translator.Query("x", Segment(0, 1))),
              (std::vector<std::string>{"kind_probe/translator"}));
}

TEST_F(GearTest, OffsetsAreStringIndicesNotBytes) {
    WriteModule("utf16_translator", R"(
export function create({ engine }) {
    const { context } = engine;
    return {
        *translate(input, segment) {
            yield { text: `${segment.start}-${segment.end}-${segment.length}` };
            yield { text: `${context.caretPos}` };
        },
    };
}
)");
    engine_->context()->set_input("中文");
    engine_->context()->set_caret_pos(3);
    JsTranslator translator(TicketFor("utf16_translator"), host_);
    EXPECT_EQ(Texts(translator.Query("中文", Segment(0, 6))),
              (std::vector<std::string>{"0-2-2", "1"}));
}

TEST_F(GearTest, CandidateOffsetsAreStringIndices) {
    WriteModule("utf16_candidate_filter", R"(
export function create() {
    return {
        *filter(translation) {
            for (const candidate of translation) {
                yield { text: `${candidate.start}-${candidate.end}` };
            }
        },
    };
}
)");
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 3, 6, "中"));
    JsFilter filter(TicketFor("utf16_candidate_filter"), host_);
    engine_->context()->set_input("中文");
    Segmentation& composition = engine_->context()->composition();
    composition.clear();
    composition.AddSegment(Segment(0, 6));
    ASSERT_TRUE(filter.AppliesToSegment(&composition.back()));
    CandidateList candidates;
    an<Translation> result = filter.Apply(source, &candidates);
    EXPECT_EQ(Texts(result), (std::vector<std::string>{"1-2"}));
}

TEST_F(GearTest, SegmentArgumentOutlivesTheFirstCandidate) {
    WriteModule("live_segment_translator", R"(
export function create() {
    return {
        *translate(input, segment) {
            yield { text: `${segment.start}-${segment.end}` };
            yield { text: segment.tags.join(",") };
        },
    };
}
)");
    engine_->context()->set_input("abcde");
    JsTranslator translator(TicketFor("live_segment_translator"), host_);
    Segment segment(2, 5);
    segment.tags.insert("abc");
    const std::vector<std::string> texts =
        Texts(translator.Query("abc", segment));
    EXPECT_EQ(texts, (std::vector<std::string>{"2-5", "abc"}));
}

TEST_F(GearTest, FilterSeesItsSegmentWhileItRuns) {
    WriteModule("live_segment_filter", R"(
export function create({ engine }) {
    const { context } = engine;
    return {
        *filter(translation) {
            yield { text: "first" };
            yield { text: `end=${context.segment.end}` };
        },
    };
}
)");
    JsFilter filter(TicketFor("live_segment_filter"), host_);
    Segment segment(0, 3);
    const std::vector<std::string> texts =
        Texts(RunFilter(engine_.get(), filter, ThreeCandidates()));
    EXPECT_EQ(texts, (std::vector<std::string>{"first", "end=3"}));
}

TEST_F(GearTest, EveryEventReachesItsCallback) {
    WriteModule("event_recorder", R"(
export function create({ engine }) {
    const { context } = engine;
    const seen = [];
    const record = (entry) => {
        seen.push(entry);
        context.setProperty("events", seen.join(","));
    };
    context.on("commit", () => record("commit"));
    context.on("update", () => record("update"));
    context.on("select", () => record("select"));
    context.on("delete", () => record("delete"));
    context.on("abort", () => record("abort"));
    context.on("optionUpdate", (name) => record(`optionUpdate:${name}`));
    context.on("propertyUpdate", (name) => {
        // Writing down what happened is itself a property change.
        if (name !== "events") record(`propertyUpdate:${name}`);
    });
    context.on("unhandledKey", (key) => record(`unhandledKey:${key.repr}`));
    return {};
}
)");
    JsProcessor recorder(TicketFor("event_recorder"), host_);
    Context* context = engine_->context();

    // Only what one trigger added counts, so a callback that fires for the
    // wrong notifier shows up as an extra entry.
    const auto events_of = [context](const std::function<void()>& trigger) {
        const std::string before = context->get_property("events");
        trigger();
        const std::string after = context->get_property("events");
        return after.size() > before.size()
                   ? after.substr(before.size() + (before.empty() ? 0 : 1))
                   : std::string();
    };

    context->set_input("abc");
    const auto mount = [&] {
        Segment fresh(0, 3);
        fresh.menu = New<Menu>();
        fresh.menu->AddTranslation(ThreeCandidates());
        fresh.menu->Prepare(1);
        context->composition().clear();
        context->composition().AddSegment(fresh);
    };

    // Those two need a segment with candidates, and the engine may recompose
    // between triggers.
    mount();
    EXPECT_EQ(events_of([&] { context->Select(0); }), "select");
    mount();
    EXPECT_EQ(events_of([&] { context->DeleteCandidate(0); }), "delete");
    EXPECT_EQ(events_of([&] { context->Commit(); }), "commit,update");
    EXPECT_EQ(events_of([&] { context->AbortComposition(); }), "update,abort");
    EXPECT_EQ(events_of([&] { context->set_option("some_option", true); }),
              "optionUpdate:some_option");
    EXPECT_EQ(events_of([&] { context->set_property("some_property", "v"); }),
              "propertyUpdate:some_property");
    EXPECT_EQ(events_of([&] { engine_->ProcessKey(KeyEvent("a")); }),
              "unhandledKey:a");
}

TEST_F(GearTest, EventCallbackCanSubscribeForItsComponent) {
    WriteModule("nested_event_subscription", R"(
export function create({ engine }) {
    const { context } = engine;
    let installed = false;
    context.on("propertyUpdate", (name) => {
        if (name !== "install" || installed) return;
        installed = true;
        context.on("propertyUpdate", (inner) => {
            if (inner !== "trigger") return;
            context.setProperty("nested", "1");
        });
    });
    return {};
}
)");
    {
        JsProcessor processor(TicketFor("nested_event_subscription"), host_);
        Context* context = engine_->context();
        context->set_property("install", "1");
        context->set_property("trigger", "1");
        EXPECT_EQ(context->get_property("nested"), "1");
    }
    engine_->context()->set_property("trigger", "2");
    EXPECT_EQ(engine_->context()->get_property("nested"), "1");
}

TEST_F(GearTest, SegmentorCannotDropConfirmedSegments) {
    WriteModule("reaching_segmentor", R"(
export function create() {
    return {
        segment() {
            // Ask to re-segment from the beginning, past what is already
            // confirmed. Rime does not allow that, and the host must not take
            // the confirmed segments away on the way.
            return { segments: [{ start: 0, end: 1, tags: ["redo"] }] };
        },
    };
}
)");
    JsSegmentor segmentor(TicketFor("reaching_segmentor"), host_);
    Segmentation segmentation;
    segmentation.AddSegment(Segment(0, 2));
    segmentation.back().status = Segment::kSelected;
    segmentation.Forward();
    segmentation.AddSegment(Segment(2, 3));

    EXPECT_TRUE(segmentor.Proceed(&segmentation));
    ASSERT_EQ(segmentation.size(), 2U);
    EXPECT_EQ(segmentation[0].end, 2U);
    EXPECT_EQ(segmentation[0].status, Segment::kSelected);
    EXPECT_EQ(segmentation[1].end, 3U);
}

TEST_F(GearTest, DeleteCandidateWithoutACandidateIsRefused) {
    WriteModule("deleting_translator", R"(
export function create({ engine }) {
    return {
        *translate() {
            // A segment that has no menu yet is what a composition looks like
            // before its translators have answered.
            yield { text: String(engine.context.deleteCandidate(0)) };
            yield { text: String(engine.context.deleteCurrentSelection()) };
            yield { text: engine.context.input };
        },
    };
}
)");
    JsTranslator translator(TicketFor("deleting_translator"), host_);
    engine_->context()->PushInput("abc");
    Segment untranslated(0, 3);
    engine_->context()->composition().AddSegment(untranslated);

    // Upstream librime reads the candidate at the index without checking that
    // one exists, so this has to be answered false before it gets there.
    EXPECT_EQ(Texts(translator.Query("abc", Segment(0, 3))),
              (std::vector<std::string>{"false", "false", "abc"}));
}

TEST_F(GearTest, ShowOnEmptyShowsEmptyInputCandidatesAndChains) {
    const auto module_file = Service::instance().deployer().user_data_dir /
                             "js" / "empty_input_requester.js";
    WriteFile(module_file, R"(
export function create({ engine, kind }) {
    const context = engine.context;
    if (kind === "processor") {
        context.on("commit", () => {
            context.showOnEmpty(["prediction"]);
            context.showOnEmpty(["extra"]);
        });
    }
    return {
        segment(segmentation) {
            if (segmentation.input) {
                return {
                    segments: [{
                        start: 0,
                        end: segmentation.input.length,
                        tags: ["abc"],
                    }],
                };
            }
        },
        *translate(input, segment) {
            if (input === "" && segment.hasTag("prediction")) {
                yield { text: "next", type: "predict" };
            }
        },
        process() { return "noop"; },
    };
})");
    WriteFile(module_file.parent_path() / "empty_input_requester_b.js", R"(
export function create({ engine, kind }) {
    if (kind === "processor") {
        engine.context.on("commit", () => {
            engine.context.showOnEmpty(["second"]);
        });
    }
    return { process() { return "noop"; } };
})");

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("schema/schema_id", "empty_input_test"));
    ASSERT_TRUE(config->SetString("schema/name", "empty input test"));
    ASSERT_TRUE(config->SetInt("menu/page_size", 5));
    auto processors = New<ConfigList>();
    processors->Append(
        New<ConfigValue>("js_processor@./empty_input_requester.js"));
    processors->Append(
        New<ConfigValue>("js_processor@./empty_input_requester_b.js"));
    ASSERT_TRUE(config->SetItem("engine/processors", processors));
    auto segmentors = New<ConfigList>();
    segmentors->Append(
        New<ConfigValue>("js_segmentor@./empty_input_requester.js"));
    ASSERT_TRUE(config->SetItem("engine/segmentors", segmentors));
    auto translators = New<ConfigList>();
    translators->Append(
        New<ConfigValue>("js_translator@./empty_input_requester.js"));
    ASSERT_TRUE(config->SetItem("engine/translators", translators));
    engine_->ApplySchema(engine_->schema());

    std::vector<std::string> committed;
    const auto connection = engine_->sink().connect(
        [&committed](const std::string& text) { committed.push_back(text); });
    Context* context = engine_->context();
    context->PushInput("a");
    ASSERT_TRUE(context->Commit());

    ASSERT_EQ(context->input(), "");
    ASSERT_EQ(context->composition().size(), 1U);
    Segment& placeholder = context->composition().back();
    EXPECT_EQ(placeholder.start, 0U);
    EXPECT_EQ(placeholder.end, 0U);
    EXPECT_TRUE(placeholder.HasTag("placeholder"));
    EXPECT_TRUE(placeholder.HasTag("prediction"));
    EXPECT_TRUE(placeholder.HasTag("extra"));
    EXPECT_TRUE(placeholder.HasTag("second"));
    EXPECT_TRUE(context->HasMenu());
    ASSERT_TRUE(context->GetSelectedCandidate());
    EXPECT_EQ(context->GetSelectedCandidate()->text(), "next");

    // Selecting a prediction and committing it requests another placeholder.
    ASSERT_TRUE(context->Select(0));
    ASSERT_TRUE(context->Commit());
    ASSERT_GE(committed.size(), 2U);
    EXPECT_EQ(committed.back(), "next");
    ASSERT_EQ(context->composition().size(), 1U);
    EXPECT_TRUE(context->composition().back().HasTag("placeholder"));
    EXPECT_TRUE(context->composition().back().HasTag("second"));
    EXPECT_EQ(context->GetSelectedCandidate()->text(), "next");

    context->Clear();
    EXPECT_FALSE(context->IsComposing());
    EXPECT_TRUE(context->composition().empty());

    // Real input replaces the placeholder through the normal segmentor path.
    context->PushInput("x");
    ASSERT_EQ(context->composition().size(), 1U);
    EXPECT_EQ(context->composition().back().start, 0U);
    EXPECT_EQ(context->composition().back().end, 1U);
    EXPECT_FALSE(context->composition().back().HasTag("placeholder"));
    EXPECT_TRUE(context->composition().back().HasTag("abc"));
    connection.disconnect();
}

TEST_F(GearTest, ShowOnEmptyIsCommitOnlyAndValidatesTags) {
    WriteModule("empty_request_gate", R"(
export function create({ engine, kind }) {
    const context = engine.context;
    if (kind === "processor") {
        context.on("commit", () => {
            const errors = [];
            for (const tags of ["prediction", null, [1], [""]]) {
                try {
                    context.showOnEmpty(tags);
                } catch (error) {
                    errors.push(error.name);
                }
            }
            context.setProperty("empty_request_errors", errors.join(","));
            context.showOnEmpty();
            context.showOnEmpty(["valid"]);
        });
    }
    return {
        *translate(input, segment) {
            let message = "";
            try {
                context.showOnEmpty(["late"]);
            } catch (error) {
                message = error.message;
            }
            if (input === "" && segment.hasTag("valid")) {
                yield {
                    text: message.includes("only available in a commit callback")
                        ? "gated"
                        : "unexpected",
                };
            }
        },
    };
})");

    JsProcessor processor(TicketFor("empty_request_gate"), host_);
    Context* context = engine_->context();
    context->PushInput("a");
    ASSERT_TRUE(context->Commit());

    EXPECT_EQ(context->get_property("empty_request_errors"),
              "TypeError,TypeError,TypeError,TypeError");
    ASSERT_EQ(context->composition().size(), 1U);
    Segment& placeholder = context->composition().back();
    EXPECT_TRUE(placeholder.HasTag("placeholder"));
    EXPECT_TRUE(placeholder.HasTag("valid"));
    EXPECT_FALSE(placeholder.HasTag("prediction"));

    JsTranslator translator(TicketFor("empty_request_gate"), host_);
    an<Translation> translation = translator.Query("", placeholder);
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "gated");
}

TEST(Utf8OffsetsTest, MapsBytesToUtf16Indices) {
    EXPECT_EQ(JsLength("abc"), 3u);
    EXPECT_EQ(JsLength("中文"), 2u);
    EXPECT_EQ(JsLength("a😀b"), 4u);

    EXPECT_EQ(Utf8ToJsIndex("中文", 0), 0u);
    EXPECT_EQ(Utf8ToJsIndex("中文", 3), 1u);
    EXPECT_EQ(Utf8ToJsIndex("a😀b", 1), 1u);
    EXPECT_EQ(Utf8ToJsIndex("a😀b", 5), 3u);

    EXPECT_EQ(JsToUtf8Index("中文", 1), 3u);
    EXPECT_EQ(JsToUtf8Index("a😀b", 1), 1u);
    EXPECT_EQ(JsToUtf8Index("a😀b", 3), 5u);

    // An index inside a surrogate pair stays at the start of that code point.
    EXPECT_EQ(JsToUtf8Index("a😀b", 2), 1u);
    EXPECT_EQ(Utf8ToJsIndex("a😀b", 3), 1u);
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
