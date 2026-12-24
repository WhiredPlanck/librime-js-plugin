#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/key_event.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/translation.h>

#include "gear/js_filter.h"
#include "gear/js_processor.h"
#include "gear/js_segmentor.h"
#include "gear/js_translator.h"
#include "gear_fixture.h"
#include "log_file.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace test {
namespace {

TEST_F(GearTest, TranslatorStreamsCandidates) {
    WriteModule("streaming_translator", R"(
        export function create() {
            return {
                *translate(input, segment) {
                    if (input !== "date") return;
                    yield { text: "2026-01-01", comment: "date" };
                    yield "plain";
                },
            };
        })");

    JsTranslator translator(TicketFor("streaming_translator"), host_);
    const Segment segment(0, 4);
    an<Translation> translation = translator.Query("date", segment);
    ASSERT_TRUE(translation);
    ASSERT_FALSE(translation->exhausted());

    const an<Candidate> first = translation->Peek();
    ASSERT_TRUE(first);
    EXPECT_EQ(first->text(), "2026-01-01");
    EXPECT_EQ(first->comment(), "date");
    // start and end default to the segment the script was given.
    EXPECT_EQ(first->start(), 0U);
    EXPECT_EQ(first->end(), 4U);

    ASSERT_TRUE(translation->Next());
    const an<Candidate> second = translation->Peek();
    ASSERT_TRUE(second);
    EXPECT_EQ(second->text(), "plain");

    EXPECT_FALSE(translation->Next());
    EXPECT_TRUE(translation->exhausted());
}

TEST_F(GearTest, TranslatorIgnoresNonMatchingInput) {
    WriteModule("empty_translator", R"(
        export function create() {
            return { *translate() {} };
        })");

    JsTranslator translator(TicketFor("empty_translator"), host_);
    EXPECT_FALSE(translator.Query("x", Segment(0, 1)));
}

TEST_F(GearTest, TranslatorFailureYieldsNothing) {
    WriteModule("broken_translator", R"(
        export function create() {
            return {
                *translate() { throw new Error("translator boom"); },
            };
        })");

    JsTranslator translator(TicketFor("broken_translator"), host_);
    EXPECT_FALSE(translator.Query("x", Segment(0, 1)));
}

TEST_F(GearTest, FilterConsumesTranslationAndAddsComment) {
    WriteModule("marking_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        yield candidate.with({ comment: "marked" });
                    }
                },
            };
        })");

    JsFilter filter(TicketFor("marking_filter"), host_);
    // No tagsMatch handler, so the filter applies to every segment.
    Segment segment(0, 3);
    EXPECT_TRUE(filter.AppliesToSegment(&segment));

    CandidateList candidates;
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("abc", 0, 3, "a"));
    source->Append(New<SimpleCandidate>("abc", 0, 3, "b"));

    an<Translation> result = filter.Apply(source, &candidates);
    ASSERT_TRUE(result);
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "a");
    EXPECT_EQ(result->Peek()->comment(), "marked");

    ASSERT_TRUE(result->Next());
    ASSERT_TRUE(result->Peek());
    EXPECT_EQ(result->Peek()->text(), "b");

    EXPECT_FALSE(result->Next());
}

TEST_F(GearTest, FilterTagsMatchDecidesAppliesToSegment) {
    WriteModule("tag_filter", R"(
        export function create() {
            return {
                tagsMatch(segment) { return segment.tags.includes("abc"); },
                *filter(translation) { for (const c of translation) yield c; },
            };
        })");

    JsFilter filter(TicketFor("tag_filter"), host_);
    Segment matching(0, 3);
    matching.tags.insert("abc");
    EXPECT_TRUE(filter.AppliesToSegment(&matching));

    Segment other(0, 3);
    other.tags.insert("number");
    EXPECT_FALSE(filter.AppliesToSegment(&other));
}

TEST_F(GearTest, FilterUsesSchemaTagsWithoutTagsMatchHandler) {
    WriteModule("schema_tags_filter", R"(
        export function create() {
            return {
                *filter(translation) { for (const c of translation) yield c; },
            };
        })");

    // The schema lists the tags this filter is limited to, and the script
    // leaves tagsMatch out, so the list alone decides.
    const std::filesystem::path config_file = directory_ / "tags.yaml";
    WriteFile(config_file, "schema_tags_filter:\n  tags: [abc]\n");
    auto* config = new Config;
    ASSERT_TRUE(config->LoadFromFile(config_file));
    engine_->schema()->set_config(config);

    JsFilter filter(TicketFor("schema_tags_filter"), host_);
    Segment matching(0, 3);
    matching.tags.insert("abc");
    EXPECT_TRUE(filter.AppliesToSegment(&matching));

    Segment other(0, 3);
    other.tags.insert("number");
    EXPECT_FALSE(filter.AppliesToSegment(&other));
}

TEST_F(GearTest, ProcessorMapsStringResults) {
    WriteModule("key_processor", R"(
        export function create() {
            return {
                process(key) {
                    if (key.repr === "a") return "accepted";
                    if (key.repr === "b") return "rejected";
                    return "noop";
                },
            };
        })");

    JsProcessor processor(TicketFor("key_processor"), host_);
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("a")), kAccepted);
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("b")), kRejected);
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("c")), kNoop);
}

TEST_F(GearTest, ProcessorRejectsUnknownResult) {
    WriteModule("bogus_processor", R"(
        export function create() {
            return { process() { return "bogus"; } };
        })");

    JsProcessor processor(TicketFor("bogus_processor"), host_);
    // An invalid answer is a script bug: log it and leave the key alone.
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("a")), kNoop);
}

TEST_F(GearTest, SegmentorAppliesDeclaredSegments) {
    WriteModule("abc_segmentor", R"(
        export function create() {
            return {
                segment(segmentation) {
                    if (segmentation.input === "abc") {
                        return { segments: [{ start: 0, end: 3, tags: ["abc"] }] };
                    }
                },
            };
        })");

    JsSegmentor segmentor(TicketFor("abc_segmentor"), host_);
    Segmentation segmentation;
    segmentation.Reset("abc");
    EXPECT_TRUE(segmentor.Proceed(&segmentation));
    ASSERT_EQ(segmentation.size(), 1U);
    EXPECT_EQ(segmentation[0].start, 0U);
    EXPECT_EQ(segmentation[0].end, 3U);
    EXPECT_TRUE(segmentation[0].HasTag("abc"));
}

TEST_F(GearTest, SegmentorStopsChain) {
    WriteModule("stopping_segmentor", R"(
        export function create() {
            return { segment() { return { stop: true }; } };
        })");

    JsSegmentor segmentor(TicketFor("stopping_segmentor"), host_);
    Segmentation segmentation;
    segmentation.Reset("abc");
    EXPECT_FALSE(segmentor.Proceed(&segmentation));
}

TEST_F(GearTest, ResolvesDirectoryIndexModule) {
    WriteFile(directory_ / "js" / "package" / "index.js", R"(
        export function create() {
            return { *translate() { yield { text: "from index" }; } };
        })");

    JsTranslator translator(TicketFor("package"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "from index");
}

TEST_F(GearTest, FallsBackToSharedNamespaceExport) {
    WriteModule("rime", R"(
        export function rime_js_translator() {
            return { *translate() { yield { text: "from rime.js" }; } };
        })");
    host_->runtime()->SetSharedNamespace(
        host_->runtime()->EvaluateModule(directory_ / "js" / "rime.js"));

    JsTranslator translator(TicketFor("rime_js_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "from rime.js");
}

TEST_F(GearTest, ConsoleIsSafeToCall) {
    WriteModule("console_translator", R"(
        export function create() {
            return {
                *translate() {
                    const methods = ["log", "info", "debug", "warn", "error"];
                    const returned = methods.map(
                        (name) => typeof console[name] + ":" + console[name]());
                    // Values that a plain formatter would choke on must not
                    // escape as an exception either.
                    const circular = {};
                    circular.self = circular;
                    console.log("plain", 1, true, null, undefined);
                    console.info({ nested: [1, 2] });
                    console.warn(Symbol("tag"));
                    console.error(new Error("boom"));
                    console.log(circular);
                    console.log({ toJSON() { throw new Error("no json"); } });
                    yield { text: returned.join(" ") };
                },
            };
        })");
    JsTranslator translator(TicketFor("console_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(),
              "function:undefined function:undefined function:undefined "
              "function:undefined function:undefined");
}

TEST_F(GearTest, ConsoleOutputReachesTheLog) {
#ifdef RIME_ENABLE_LOGGING
    WriteModule("console_logged", R"(
        export function create() {
            return {
                *translate() {
                    console.log("formatted", { nested: [1, 2] });
                    console.error(new Error("logged boom"));
                    // A warning flushes every sink, so the lines above are on
                    // disk by the time this returns.
                    console.warn("flush");
                    yield { text: "ok" };
                },
            };
        })");
    JsTranslator translator(TicketFor("console_logged"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());

    const std::filesystem::path log = NewestInfoLog();
    if (log.empty()) {
        GTEST_SKIP() << "no rime log directory to read back from";
    }
    const std::string content = ReadFile(log);
    // Both the component name and the formatting are part of the contract, so
    // the test reads them back from rime's own log rather than trusting that
    // the call happened.
    EXPECT_NE(
        content.find("js: 'console_logged': formatted {\"nested\":[1,2]}"),
        std::string::npos)
        << content;
    EXPECT_NE(content.find("js: 'console_logged': Error: logged boom"),
              std::string::npos)
        << content;
#else
    GTEST_SKIP() << "logging is disabled in this build";
#endif
}

TEST_F(GearTest, MissingComponentDisablesGear) {
    JsTranslator translator(TicketFor("does_not_exist"), host_);
    EXPECT_FALSE(translator.Query("x", Segment(0, 1)));
}

TEST_F(GearTest, ComponentThatFailsToLoadKeepsNoSubscriptions) {
    WriteModule("subscribing_failure", R"(
        export const hits = { count: 0 };
        export function create({ engine }) {
            engine.context.on("optionUpdate", () => { hits.count += 1; });
            throw new Error("give up");
        })");
    // Counts what the failed component's callback did, without reaching for a
    // handle the component no longer owns.
    WriteModule("subscription_probe", R"(
        import { hits } from "./subscribing_failure.js";
        export function create() {
            return { *translate() { yield { text: String(hits.count) }; } };
        })");

    // The gear stays alive: a component that has given up must be quiet even
    // before it is torn down.
    JsTranslator translator(TicketFor("subscribing_failure"), host_);
    EXPECT_FALSE(translator.Query("x", Segment(0, 1)));

    engine_->context()->set_option("later", true);

    JsTranslator probe(TicketFor("subscription_probe"), host_);
    an<Translation> translation = probe.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "0");
}

TEST_F(GearTest, DisposeRunsOnTeardown) {
    WriteModule("disposing_translator", R"(
        export function create({ engine }) {
            return {
                *translate() {},
                dispose() { engine.commitText("disposed"); },
            };
        })");

    std::string committed;
    engine_->sink().connect(
        [&committed](const string& text) { committed = text; });
    {
        JsTranslator translator(TicketFor("disposing_translator"), host_);
    }
    EXPECT_EQ(committed, "disposed");
}

TEST_F(GearTest, DisposeAcceptsSymbolDispose) {
    // Symbol.dispose is the standard name now that the engine supports it; a
    // component that only defines it must still be torn down.
    WriteModule("symbol_disposing_translator", R"(
        export function create({ engine }) {
            return {
                *translate() {},
                [Symbol.dispose]() { engine.commitText("symbol disposed"); },
            };
        })");

    std::string committed;
    engine_->sink().connect(
        [&committed](const string& text) { committed = text; });
    {
        JsTranslator translator(TicketFor("symbol_disposing_translator"),
                                host_);
    }
    EXPECT_EQ(committed, "symbol disposed");
}

TEST_F(GearTest, DisposePrefersPlainMethod) {
    // With both names present only one may run, and the documented one wins.
    WriteModule("both_disposing_translator", R"(
        export function create({ engine }) {
            return {
                *translate() {},
                dispose() { engine.commitText("plain"); },
                [Symbol.dispose]() { engine.commitText("symbol"); },
            };
        })");

    std::string committed;
    engine_->sink().connect(
        [&committed](const string& text) { committed = text; });
    {
        JsTranslator translator(TicketFor("both_disposing_translator"), host_);
    }
    EXPECT_EQ(committed, "plain");
}

TEST_F(GearTest, ModuleImportsRelativeSibling) {
    WriteFile(directory_ / "js" / "helper.js", R"(
        export function label() { return "from helper"; })");
    WriteModule("uses_helper", R"(
        import { label } from "./helper.js";
        export function create() {
            return { *translate() { yield { text: label() }; } };
        })");

    JsTranslator translator(TicketFor("uses_helper"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "relative import failed";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "from helper");
}

TEST_F(GearTest, ModuleImportsFromSubdirectory) {
    WriteFile(directory_ / "js" / "lib" / "text.js", R"(
        export const phrase = "from lib";)");
    WriteModule("uses_lib", R"(
        import { phrase } from "./lib/text.js";
        export function create() {
            return { *translate() { yield { text: phrase }; } };
        })");

    JsTranslator translator(TicketFor("uses_lib"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "subdirectory import failed";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "from lib");
}

// Two spellings of the same file have to be one module: quickjs caches by
// name, so a normalizer that leaves the text alone evaluates it twice.
TEST_F(GearTest, TwoSpellingsOfOneModuleShareAnInstance) {
    std::error_code error;
    std::filesystem::create_directories(directory_ / "lib" / "sub", error);
    WriteFile(directory_ / "lib" / "helper.js", R"(
        export const token = {};)");
    WriteFile(directory_ / "lib" / "both.js", R"(
        import { token as plain } from "./helper.js";
        import { token as indirect } from "./sub/../helper.js";
        export const same = plain === indirect;)");

    Value namespace_value =
        host_->runtime()->EvaluateModule(directory_ / "lib" / "both.js");
    ASSERT_FALSE(namespace_value.empty());
    JSContext* ctx = host_->runtime()->context();
    Value same = GetProperty(ctx, namespace_value.get(), "same");
    EXPECT_TRUE(ToBool(ctx, same.get()));

    // The same goes for the module the host evaluates: two spellings of its
    // file, one of them with "..", must yield the cached namespace rather than
    // load the file a second time. The samples rely on this, because their
    // directory is a compile-time path containing "..".
    const std::filesystem::path roundabout =
        directory_ / "lib" / "sub" / ".." / "both.js";
    Value again = host_->runtime()->EvaluateModule(roundabout);
    Value same_again = GetProperty(ctx, again.get(), "same");
    EXPECT_TRUE(ToBool(ctx, same_again.get()));
    // A counter would prove the body ran once; the equality of namespaces does
    // the same job, since a second evaluation produces a second namespace.
    EXPECT_TRUE(JS_VALUE_GET_PTR(namespace_value.get()) ==
                JS_VALUE_GET_PTR(again.get()));
}

// The environment variables that bound a script are read when a Runtime is
// created, so a test has to set one before building its own Host. The host in
// the fixture was already built without it.
class EnvironmentVariable {
public:
    EnvironmentVariable(const char* name, const char* value) : name_(name) {
#ifdef _WIN32
        _putenv_s(name_.c_str(), value);
#else
        setenv(name_.c_str(), value, 1);
#endif
    }

    ~EnvironmentVariable() {
#ifdef _WIN32
        _putenv_s(name_.c_str(), "");
#else
        unsetenv(name_.c_str());
#endif
    }

    EnvironmentVariable(const EnvironmentVariable&) = delete;
    EnvironmentVariable& operator=(const EnvironmentVariable&) = delete;

private:
    std::string name_;
};

// A script that keeps about 8 MB alive, which is over a 4 MB budget and well
// under a 64 MB one.
constexpr const char* kAllocatingTranslator = R"(
    export function create() {
        return {
            *translate() {
                const chunks = [];
                for (let i = 0; i < 500; ++i) {
                    chunks.push(new Array(1000).fill(i));
                }
                yield { text: "allocated " + chunks.length };
            },
        };
    })";

// Runs the allocating translator in a fresh Host under the given memory budget
// and returns the candidate text, or an empty string when the allocation
// failed. The budget is read when a Runtime is created, hence the fresh Host.
std::string AllocationTextUnderMemoryLimit(Engine* engine,
                                           const std::filesystem::path& modules,
                                           const char* megabytes) {
    EnvironmentVariable limit("RIME_JS_MEMORY_MB", megabytes);
    an<Host> host = std::make_shared<Host>();
    host->runtime()->SetSearchPaths({modules});
    JsTranslator translator(Ticket(engine, "", "allocating_translator"), host);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    if (!translation || !translation->Peek()) {
        return std::string();
    }
    return translation->Peek()->text();
}

TEST_F(GearTest, MemoryLimitFromEnvironmentBoundsAllocation) {
    WriteModule("allocating_translator", kAllocatingTranslator);

    // quickjs reports the exhausted budget by throwing out of the generator
    // rather than letting the script catch it, so there is no candidate at all.
    EXPECT_EQ(
        AllocationTextUnderMemoryLimit(engine_.get(), directory_ / "js", "4"),
        "");
    EXPECT_EQ(
        AllocationTextUnderMemoryLimit(engine_.get(), directory_ / "js", "64"),
        "allocated 500");
}

// What a malformed value does. Checking only that the limit is off cannot tell
// the corrected parser from atoi, because both leave it off for "-1"; the
// unit-suffixed value is what distinguishes them.
TEST_F(GearTest, MemoryLimitIgnoresAValueThatIsNotAPositiveInteger) {
    WriteModule("allocating_translator", kAllocatingTranslator);

    // "4 GB" is what someone types meaning four gigabytes, and "4x" stands in
    // for it here: a size followed by a unit. Reading the leading digits, as
    // atoi does, would apply a 4 MB budget and fail the allocation, so letting
    // the allocation through is what shows the value was refused.
    EXPECT_EQ(
        AllocationTextUnderMemoryLimit(engine_.get(), directory_ / "js", "4x"),
        "allocated 500");

    // A negative value is refused for a different reason: as a size_t it wraps
    // into an enormous limit, which removes the bound without saying so.
    EXPECT_EQ(
        AllocationTextUnderMemoryLimit(engine_.get(), directory_ / "js", "-1"),
        "allocated 500");
}

TEST_F(GearTest, TimeoutFromEnvironmentInterruptsARunawayScript) {
    WriteModule("runaway_translator", R"(
        export function create() {
            return {
                *translate() {
                    for (;;) {
                    }
                    yield { text: "unreachable" };
                },
            };
        })");

    EnvironmentVariable timeout("RIME_JS_TIMEOUT_MS", "20");
    an<Host> host = std::make_shared<Host>();
    host->runtime()->SetSearchPaths({directory_ / "js"});
    JsTranslator translator(TicketFor("runaway_translator"), host);

    // The interrupt handler ends the call; the generator never yields, so the
    // translation is either absent or empty.
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    EXPECT_TRUE(!translation || !translation->Peek());
}

TEST_F(GearTest, ComponentLifecycleDoesNotLeak) {
    WriteModule("leak_translator", R"(
        export function create() {
            return {
                *translate() {
                    for (let i = 0; i < 3; ++i) yield { text: "c" + i };
                },
            };
        })");
    WriteModule("leak_filter", R"(
        export function create() {
            return {
                tagsMatch(segment) { return segment.tags.includes("abc"); },
                *filter(translation) {
                    for (const candidate of translation) yield candidate;
                },
            };
        })");
    WriteModule("leak_processor", R"(
        export function create({ engine }) {
            return {
                process() {
                    return engine.context.getOption("no_such_option")
                               ? "accepted" : "noop";
                },
            };
        })");
    WriteModule("leak_segmentor", R"(
        export function create() {
            return {
                segment(segmentation) {
                    if (!segmentation.input.length) return;
                    return { segments: [{ start: 0, end: 1 }] };
                },
            };
        })");

    auto drain = [](an<Translation> translation) {
        while (translation && !translation->exhausted()) {
            translation->Peek();
            translation->Next();
        }
    };

    auto cycle = [&] {
        JsTranslator translator(TicketFor("leak_translator"), host_);
        drain(translator.Query("x", Segment(0, 1)));

        JsFilter filter(TicketFor("leak_filter"), host_);
        Segment segment(0, 1);
        segment.tags.insert("abc");
        CandidateList candidates;
        auto source = New<FifoTranslation>();
        source->Append(New<SimpleCandidate>("abc", 0, 1, "a"));
        source->Append(New<SimpleCandidate>("abc", 0, 1, "bc"));
        drain(filter.Apply(source, &candidates));

        JsProcessor processor(TicketFor("leak_processor"), host_);
        processor.ProcessKeyEvent(KeyEvent("F4"));

        JsSegmentor segmentor(TicketFor("leak_segmentor"), host_);
        Segmentation segmentation;
        segmentation.Reset("2026-01-01");
        segmentor.Proceed(&segmentation);
    };

    // The first pass loads the modules and registers what they touch; measure
    // from there so one-time allocations are not mistaken for a leak, and give
    // the caches a second pass to settle before comparing.
    cycle();
    for (int i = 0; i < 100; ++i) {
        cycle();
    }
    const size_t baseline = host_->runtime()->GarbageCollect();
    for (int i = 0; i < 100; ++i) {
        cycle();
    }
    const size_t after = host_->runtime()->GarbageCollect();

    // Every value a component creates must be released when it is destroyed.
    // The slack covers atom and shape caches, which the engine keeps.
    EXPECT_LT(after, baseline + 4 * 1024)
        << "heap grew from " << baseline << " to " << after << " bytes over "
        << "100 component lifecycles";
}

TEST_F(GearTest, ModuleCanImportLibcModules) {
    WriteModule("uses_std", R"(
        import * as std from "std";
        export function create() {
            return { *translate() { yield { text: typeof std.open }; } };
        })");

    JsTranslator translator(TicketFor("uses_std"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "std could not be imported";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "function");
}

TEST_F(GearTest, ThrowingDisposeDoesNotBreakLaterGears) {
    WriteModule("throwing_dispose", R"(
        export function create() {
            return { *translate() {}, dispose() { throw new Error("dispose boom"); } };
        })");
    WriteModule("healthy_translator", R"(
        export function create() {
            return { *translate() { yield { text: "alive" }; } };
        })");

    {
        JsTranslator doomed(TicketFor("throwing_dispose"), host_);
    }

    JsTranslator survivor(TicketFor("healthy_translator"), host_);
    an<Translation> translation = survivor.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "alive");
}

TEST_F(GearTest, AbandonedTranslationClosesIterator) {
    WriteModule("closing_translator", R"(
        export function create({ engine }) {
            return {
                *translate() {
                    try {
                        yield { text: "first" };
                        yield { text: "second" };
                    } finally {
                        engine.commitText("closed");
                    }
                },
            };
        })");
    std::string committed;
    engine_->sink().connect(
        [&committed](const string& text) { committed = text; });
    {
        JsTranslator translator(TicketFor("closing_translator"), host_);
        an<Translation> translation = translator.Query("x", Segment(0, 1));
        ASSERT_TRUE(translation);
        ASSERT_TRUE(translation->Peek());
        EXPECT_EQ(translation->Peek()->text(), "first");
    }
    EXPECT_EQ(committed, "closed");
}

TEST_F(GearTest, ThrowingFinallyOnCloseDoesNotEscape) {
    // Closing runs the generator's `finally`, which the script may have made
    // throw. That cannot escape a destructor, and later components must still
    // load and work.
    WriteModule("angry_closing_translator", R"(
        export function create() {
            return {
                *translate() {
                    try {
                        yield { text: "first" };
                    } finally {
                        throw new Error("close boom");
                    }
                },
            };
        })");
    WriteModule("after_closing", R"(
        export function create() {
            return { *translate() { yield { text: "still works" }; } };
        })");
    {
        JsTranslator translator(TicketFor("angry_closing_translator"), host_);
        an<Translation> translation = translator.Query("x", Segment(0, 1));
        ASSERT_TRUE(translation);
        ASSERT_TRUE(translation->Peek());
    }
    JsTranslator translator(TicketFor("after_closing"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "still works");
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
