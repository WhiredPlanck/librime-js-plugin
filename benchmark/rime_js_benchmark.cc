// A repeatable performance and memory baseline for the plugin. It is built
// only with RIME_JS_BUILD_BENCHMARKS=ON and run one case per process, so the
// resident-set delta belongs to that case alone. The case layout and the
// process-memory helper are borrowed from librime-qjs's benchmark.

#include <rime/candidate.h>
#include <rime/common.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/dict/prism.h>
#include <rime/dict/table.h>
#include <rime/dict/vocabulary.h>
#include <rime/engine.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/ticket.h>
#include <rime/translation.h>
#include <rime_api.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "gear/js_filter.h"
#include "gear/js_translator.h"
#include "host.h"
#include "process_memory.h"

#ifndef RIME_JS_SAMPLE_DIR
#error "RIME_JS_SAMPLE_DIR must point at the sample directory"
#endif

namespace rime {
namespace js {
namespace {

constexpr double kMiB = 1024.0 * 1024.0;

struct Result {
    std::string name;
    double load_ms = 0;
    double rss_total_mib = 0;
    double rss_delta_mib = 0;
    double op_us = 0;
    int repeat = 0;
    bool failed = false;
};

double RssMiB() {
    size_t vm_usage = 0;
    size_t resident = 0;
    getMemoryUsage(vm_usage, resident);
    return static_cast<double>(resident) / kMiB;
}

double SinceMs(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now() - start)
        .count();
}

double SinceUs(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::micro>(
               std::chrono::steady_clock::now() - start)
        .count();
}

std::filesystem::path MakeTempDir() {
    const auto stamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code error;
    const auto base = std::filesystem::temp_directory_path(error);
    if (error) {
        return {};
    }
    auto dir = base / ("rime-js-bench-" + std::to_string(stamp));
    std::filesystem::create_directories(dir / "js", error);
    if (error) {
        return {};
    }
    return dir;
}

struct RimeSession {
    std::filesystem::path dir;
    std::string data;
    RimeTraits traits{};
    RimeApi* api = nullptr;
    bool initialized = false;

    RimeSession() {
        dir = MakeTempDir();
        if (dir.empty()) {
            return;
        }
        data = dir.string();
        RIME_STRUCT_INIT(RimeTraits, traits);
        traits.shared_data_dir = data.c_str();
        traits.user_data_dir = data.c_str();
        traits.prebuilt_data_dir = data.c_str();
        traits.staging_dir = data.c_str();
        traits.log_dir = data.c_str();
        traits.app_name = "rime.js.bench";

        api = rime_get_api();
        if (!api)
            return;
        api->setup(&traits);
        api->initialize(&traits);
        initialized = true;
    }

    ~RimeSession() {
        if (initialized)
            api->finalize();
        std::error_code error;
        std::filesystem::remove_all(dir, error);
    }
};

struct Bench {
    std::filesystem::path dir;
    the<Engine> engine;
    an<Host> host;

    explicit Bench(const std::filesystem::path& directory)
        : dir(directory),
          engine(Engine::Create()),
          host(std::make_shared<Host>()) {
        if (host) {
            host->runtime()->SetSearchPaths(
                {std::filesystem::path(RIME_JS_SAMPLE_DIR) / "js",
                 directory / "js"});
        }
    }

    Ticket TicketFor(const std::string& name) const {
        return Ticket(engine.get(), "", name);
    }
};

an<Translation> MakeSource(size_t count, const std::string& comment) {
    auto source = New<FifoTranslation>();
    for (size_t i = 0; i < count; ++i) {
        source->Append(New<SimpleCandidate>("bench", 0, 5,
                                            "w" + std::to_string(i), comment));
    }
    return source;
}

std::string Utf8(char32_t code) {
    std::string text;
    if (code < 0x80) {
        text += static_cast<char>(code);
    } else if (code < 0x800) {
        text += static_cast<char>(0xC0 | (code >> 6));
        text += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        text += static_cast<char>(0xE0 | (code >> 12));
        text += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
    }
    return text;
}

// The aux filter reads its table from the user data directory on the first
// lookup. The shape is what matters for memory, so the benchmark writes 40,502
// rows rather than shipping the rime-frost file.
bool WriteAuxTable(const std::filesystem::path& dir,
                   size_t rows,
                   std::string* first) {
    const auto file = dir / "lua" / "aux_code" / "moqi_aux_code.txt";
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    if (error) {
        return false;
    }
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    if (!output) {
        return false;
    }
    for (size_t i = 0; i < rows; ++i) {
        const std::string text = Utf8(0x4E00 + i);
        if (i == 0) {
            *first = text;
        }
        output << text << "=n" << i << "\n";
    }
    return static_cast<bool>(output);
}

bool WriteNativeTable(const std::filesystem::path& dir,
                      const std::string& name,
                      const std::string& code,
                      size_t rows) {
    Syllabary syllabary{code};
    Prism prism(dir / (name + ".prism.bin"));
    if (!prism.Build(syllabary) || !prism.Save()) {
        return false;
    }
    Vocabulary vocabulary;
    SyllableId id = 0;
    for (size_t i = 0; i < rows; ++i) {
        const std::string text = code + std::to_string(i);
        if (!vocabulary.AddEntry(text, &id, 1,
                                 1.0 - static_cast<double>(i) / rows)) {
            return false;
        }
    }
    Table table(dir / (name + ".table.bin"));
    return table.Build(syllabary, vocabulary, rows) && table.Save();
}

bool WriteText(const std::filesystem::path& file, const std::string& text) {
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    if (error) {
        return false;
    }
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output << text;
    return static_cast<bool>(output);
}

void Drain(const an<Translation>& translation) {
    while (translation && !translation->exhausted()) {
        translation->Peek();
        translation->Next();
    }
}

Result RunRuntime(Bench& bench) {
    (void)bench;
    Result result;
    result.name = "runtime";
    result.rss_total_mib = RssMiB();
    return result;
}

Result RunLoadSortByPinyin(Bench& bench) {
    Result result;
    result.name = "load/sort_by_pinyin";
    const double before = RssMiB();
    const auto started = std::chrono::steady_clock::now();
    JsFilter filter(bench.TicketFor("sort_by_pinyin"), bench.host);
    result.load_ms = SinceMs(started);
    result.rss_total_mib = RssMiB();
    result.rss_delta_mib = std::max(0.0, result.rss_total_mib - before);
    (void)filter;
    return result;
}

constexpr const char* kIdentityFilterSource = R"(
export function create() {
    return {
        *filter(translation) {
            yield* translation;
        },
    };
}
)";

Result RunFilterIdentity(Bench& bench, int repeat) {
    Result result;
    result.name = "filter/identity";
    result.repeat = repeat;

    if (!WriteText(bench.dir / "js" / "identity_filter.js",
                   kIdentityFilterSource)) {
        std::cerr << "cannot write the identity filter module\n";
        result.failed = true;
        return result;
    }

    const double before = RssMiB();
    const auto load_started = std::chrono::steady_clock::now();
    JsFilter filter(bench.TicketFor("identity_filter"), bench.host);
    result.load_ms = SinceMs(load_started);
    result.rss_total_mib = RssMiB();
    result.rss_delta_mib = std::max(0.0, result.rss_total_mib - before);

    bench.engine->context()->set_input("nihao");
    for (int i = 0; i < 10; ++i) {
        CandidateList candidates;
        Drain(filter.Apply(MakeSource(100, "［ni］"), &candidates));
    }

    const auto started = std::chrono::steady_clock::now();
    for (int i = 0; i < repeat; ++i) {
        CandidateList candidates;
        Drain(filter.Apply(MakeSource(100, "［ni］"), &candidates));
    }
    result.op_us = SinceUs(started) / repeat;
    return result;
}

Result RunFilterSortByPinyin(Bench& bench, int repeat) {
    Result result;
    result.name = "filter/sort_by_pinyin";
    result.repeat = repeat;

    const double before = RssMiB();
    const auto load_started = std::chrono::steady_clock::now();
    JsFilter filter(bench.TicketFor("sort_by_pinyin"), bench.host);
    result.load_ms = SinceMs(load_started);
    result.rss_total_mib = RssMiB();
    result.rss_delta_mib = std::max(0.0, result.rss_total_mib - before);

    bench.engine->context()->set_input("nihao");
    for (int i = 0; i < 10; ++i) {
        CandidateList candidates;
        Drain(filter.Apply(MakeSource(100, "［ni］"), &candidates));
    }

    const auto started = std::chrono::steady_clock::now();
    for (int i = 0; i < repeat; ++i) {
        CandidateList candidates;
        Drain(filter.Apply(MakeSource(100, "［ni］"), &candidates));
    }
    result.op_us = SinceUs(started) / repeat;
    return result;
}

Result RunFilterAux(Bench& bench, int repeat) {
    Result result;
    result.name = "filter/aux_lookup";
    result.repeat = repeat;

    std::string first;
    if (!WriteAuxTable(bench.dir, 40502, &first)) {
        std::cerr << "cannot write the aux table\n";
        result.failed = true;
        return result;
    }

    const double before = RssMiB();
    const auto load_started = std::chrono::steady_clock::now();
    JsFilter filter(bench.TicketFor("aux_lookup_filter"), bench.host);
    bench.engine->context()->set_input("`n");
    auto first_source = New<FifoTranslation>();
    first_source->Append(New<SimpleCandidate>("bench", 0, 2, first));
    CandidateList first_candidates;
    Drain(filter.Apply(first_source, &first_candidates));
    result.load_ms = SinceMs(load_started);
    result.rss_total_mib = RssMiB();
    result.rss_delta_mib = std::max(0.0, result.rss_total_mib - before);

    const auto started = std::chrono::steady_clock::now();
    for (int i = 0; i < repeat; ++i) {
        bench.engine->context()->set_input("`n");
        auto source = New<FifoTranslation>();
        source->Append(New<SimpleCandidate>("bench", 0, 2, first));
        CandidateList candidates;
        Drain(filter.Apply(source, &candidates));
    }
    result.op_us = SinceUs(started) / repeat;
    return result;
}

Result RunTranslatorDate(Bench& bench, int repeat) {
    Result result;
    result.name = "translator/date";
    result.repeat = repeat;

    const double before = RssMiB();
    const auto load_started = std::chrono::steady_clock::now();
    JsTranslator translator(bench.TicketFor("date_translator"), bench.host);
    result.load_ms = SinceMs(load_started);
    result.rss_total_mib = RssMiB();
    result.rss_delta_mib = std::max(0.0, result.rss_total_mib - before);

    Segment segment(0, 4);
    for (int i = 0; i < 10; ++i) {
        Drain(translator.Query("date", segment));
    }
    const auto started = std::chrono::steady_clock::now();
    for (int i = 0; i < repeat; ++i) {
        Drain(translator.Query("date", segment));
    }
    result.op_us = SinceUs(started) / repeat;
    return result;
}

// A generated dictionary with many entries under one code makes the cost of
// materializing native translator results visible. The plain case uses the
// default 1000-candidate limit, the limited case passes limit = 5, and the lazy
// case pulls five candidates from iterate() before breaking.
Result RunTranslatorNative(Bench& bench,
                           int repeat,
                           const std::string& name,
                           int limit,
                           bool lazy = false) {
    Result result;
    result.name = name;
    result.repeat = repeat;

    const std::string dictionary = "native_query_dict";
    const std::string input = "a";
    if (!WriteNativeTable(bench.dir, dictionary, input, 1200)) {
        std::cerr << "cannot write the native query dictionary\n";
        result.failed = true;
        return result;
    }

    Config* config = bench.engine->schema()->config();
    config->SetString("native_query/dictionary", dictionary);
    config->SetString("native_query/prism", dictionary);
    config->SetBool("native_query/enable_completion", false);
    config->SetBool("native_query/enable_sentence", false);
    config->SetBool("native_query/enable_user_dict", false);
    if (!lazy && limit > 0) {
        config->SetInt("native_query/limit", limit);
    }
    const std::string module = lazy ? R"(
export function create({ engine, namespace }) {
    const table = engine.translator("table_translator", { namespace });
    return {
        *translate(input, segment) {
            let count = 0;
            let first = "";
            for (const candidate of table.iterate(input, segment)) {
                if (count === 0) first = candidate.text;
                count++;
                if (count === 5) break;
            }
            yield { text: `${count}:${first}` };
        },
    };
}
)"
                                    : R"(
export function create({ engine, namespace }) {
    const config = engine.schema.config;
    const table = engine.translator("table_translator", { namespace });
    const limit = config.getInt(`${namespace}/limit`);
    return {
        *translate(input, segment) {
            const hits = limit === undefined
                ? table.query(input, segment)
                : table.query(input, segment, limit);
            yield { text: `${hits.length}:${hits[0] ? hits[0].text : ""}` };
        },
    };
}
)";
    if (!WriteText(bench.dir / "js" / "native_query.js", module)) {
        std::cerr << "cannot write the native query module\n";
        result.failed = true;
        return result;
    }

    bench.engine->context()->set_input(input);
    const double before = RssMiB();
    const auto load_started = std::chrono::steady_clock::now();
    JsTranslator translator(bench.TicketFor("native_query"), bench.host);
    result.load_ms = SinceMs(load_started);
    result.rss_total_mib = RssMiB();
    result.rss_delta_mib = std::max(0.0, result.rss_total_mib - before);

    Segment segment(0, input.size());
    segment.tags.insert("abc");
    for (int i = 0; i < 10; ++i) {
        Drain(translator.Query(input, segment));
    }
    const auto started = std::chrono::steady_clock::now();
    for (int i = 0; i < repeat; ++i) {
        Drain(translator.Query(input, segment));
    }
    result.op_us = SinceUs(started) / repeat;
    return result;
}

void PrintJson(const Result& result) {
    std::cout << std::fixed << std::setprecision(2) << "{\"case\":\""
              << result.name << "\",\"load_ms\":" << result.load_ms
              << ",\"rss_total_mib\":" << result.rss_total_mib
              << ",\"rss_delta_mib\":" << result.rss_delta_mib
              << ",\"op_us\":" << result.op_us
              << ",\"repeat\":" << result.repeat << "}\n";
}

int Usage() {
    std::cerr
        << "usage: rime-js-benchmark --case NAME [--repeat N]\n"
        << "cases: runtime, load/sort_by_pinyin, filter/sort_by_pinyin,\n"
        << "       filter/identity, filter/aux_lookup, translator/date,\n"
        << "       translator/native_query, translator/native_query_limited,\n"
        << "       translator/native_query_lazy\n";
    return 2;
}

}  // namespace
}  // namespace js
}  // namespace rime

int main(int argc, char** argv) {
    std::string case_name;
    int repeat = 1000;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--case" && i + 1 < argc) {
            case_name = argv[++i];
        } else if (arg == "--repeat" && i + 1 < argc) {
            repeat = std::max(1, std::atoi(argv[++i]));
        } else if (arg == "--help" || arg == "-h") {
            return rime::js::Usage();
        } else {
            std::cerr << "unknown argument: " << arg << "\n";
            return rime::js::Usage();
        }
    }
    if (case_name.empty())
        return rime::js::Usage();

    rime::js::RimeSession session;
    if (!session.initialized) {
        std::cerr << "cannot initialize the rime service\n";
        return 1;
    }

    rime::js::Result result;
    {
        rime::js::Bench bench(session.dir);
        if (!bench.engine || !bench.host) {
            std::cerr << "cannot create the rime engine or JavaScript host\n";
            return 1;
        }

        if (case_name == "runtime") {
            result = rime::js::RunRuntime(bench);
        } else if (case_name == "load/sort_by_pinyin") {
            result = rime::js::RunLoadSortByPinyin(bench);
        } else if (case_name == "filter/sort_by_pinyin") {
            result = rime::js::RunFilterSortByPinyin(bench, repeat);
        } else if (case_name == "filter/identity") {
            result = rime::js::RunFilterIdentity(bench, repeat);
        } else if (case_name == "filter/aux_lookup") {
            result = rime::js::RunFilterAux(bench, repeat);
        } else if (case_name == "translator/date") {
            result = rime::js::RunTranslatorDate(bench, repeat);
        } else if (case_name == "translator/native_query") {
            result = rime::js::RunTranslatorNative(bench, repeat, case_name, 0);
        } else if (case_name == "translator/native_query_limited") {
            result = rime::js::RunTranslatorNative(bench, repeat, case_name, 5);
        } else if (case_name == "translator/native_query_lazy") {
            result = rime::js::RunTranslatorNative(bench, repeat, case_name, 0,
                                                   true);
        } else {
            std::cerr << "unknown case: " << case_name << "\n";
            return rime::js::Usage();
        }
    }

    if (result.failed) {
        return 1;
    }
    rime::js::PrintJson(result);
    return 0;
}
