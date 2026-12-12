// A repeatable performance and memory baseline for the plugin. It is built
// only with RIME_JS_BUILD_BENCHMARKS=ON and run one case per process, so the
// resident-set delta belongs to that case alone. The case layout and the
// process-memory helper are borrowed from librime-qjs's benchmark.

#include <rime/candidate.h>
#include <rime/common.h>
#include <rime/config.h>
#include <rime/context.h>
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
#include <iomanip>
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
    size_t rows = 0;
    double table_mib = 0;
    double load_ms = 0;
    double rss_total_mib = 0;
    double rss_delta_mib = 0;
    double op_us = 0;
    int repeat = 0;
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
    auto dir = std::filesystem::temp_directory_path(error) /
               ("rime-js-bench-" + std::to_string(stamp));
    std::filesystem::create_directories(dir / "js", error);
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
                {std::filesystem::path(RIME_JS_SAMPLE_DIR) / "js"});
        }
    }

    Ticket TicketFor(const std::string& name) const {
        return Ticket(engine.get(), name);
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

std::filesystem::path GenerateShortTable(Bench& bench, size_t rows) {
    const auto path = bench.dir / "short.tsv";
    std::ofstream out(path, std::ios::binary);
    for (size_t i = 0; i < rows; ++i) {
        out << "w" << std::setw(5) << std::setfill('0') << i << '\t' << "c"
            << std::setw(5) << std::setfill('0') << i << '\n';
    }
    return path;
}

bool FlipDictionary(const std::filesystem::path& source,
                    const std::filesystem::path& target,
                    size_t* rows,
                    double* table_mib) {
    std::ifstream in(source, std::ios::binary);
    if (!in)
        return false;
    std::ofstream out(target, std::ios::binary);
    if (!out)
        return false;

    *rows = 0;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#')
            continue;
        const size_t tab = line.find('\t');
        if (tab == std::string::npos || tab == 0)
            continue;
        std::string word = line.substr(0, tab);
        std::string info = line.substr(tab + 1);
        if (!info.empty() && info.back() == '\r')
            info.pop_back();
        if (word.empty() || info.empty())
            continue;
        for (char& ch : info) {
            if (ch == '\t')
                ch = ' ';
        }
        out << info << '\t' << word << '\n';
        ++*rows;
    }
    out.close();
    if (*rows == 0)
        return false;
    *table_mib = static_cast<double>(std::filesystem::file_size(target)) / kMiB;
    return true;
}

Result RunSearchTable(Bench& bench,
                      const std::string& name,
                      const std::filesystem::path& table,
                      size_t rows,
                      double table_mib,
                      int repeat) {
    Result result;
    result.name = name;
    result.rows = rows;
    result.table_mib = table_mib;
    result.repeat = repeat;

    bench.engine->schema()->config()->SetString("search_filter/table",
                                                table.string());
    const double before = RssMiB();
    const auto load_started = std::chrono::steady_clock::now();
    JsFilter filter(bench.TicketFor("search_filter"), bench.host);
    result.load_ms = SinceMs(load_started);
    result.rss_total_mib = RssMiB();
    result.rss_delta_mib = std::max(0.0, result.rss_total_mib - before);

    if (repeat <= 0) {
        (void)filter;
        return result;
    }

    bench.engine->context()->set_input("nihao`c12345");
    auto make_source = [] {
        auto source = New<FifoTranslation>();
        for (int i = 0; i < 100; ++i) {
            const std::string text =
                i == 50 ? "w12345" : "w" + std::to_string(i);
            source->Append(New<SimpleCandidate>("table", 0, 12, text));
        }
        return source;
    };

    for (int i = 0; i < 10; ++i) {
        CandidateList candidates;
        Drain(filter.Apply(make_source(), &candidates));
    }
    const auto started = std::chrono::steady_clock::now();
    for (int i = 0; i < repeat; ++i) {
        CandidateList candidates;
        Drain(filter.Apply(make_source(), &candidates));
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

void PrintJson(const Result& result) {
    std::cout << std::fixed << std::setprecision(2) << "{\"case\":\""
              << result.name << "\",\"rows\":" << result.rows
              << ",\"table_mib\":" << result.table_mib
              << ",\"load_ms\":" << result.load_ms
              << ",\"rss_total_mib\":" << result.rss_total_mib
              << ",\"rss_delta_mib\":" << result.rss_delta_mib
              << ",\"op_us\":" << result.op_us
              << ",\"repeat\":" << result.repeat << "}\n";
}

std::string DataFromEnvironment(const char* name) {
    const char* value = std::getenv(name);
    return value ? value : "";
}

int Usage() {
    std::cerr
        << "usage: rime-js-benchmark --case NAME [--data FILE] [--repeat N]\n"
        << "cases: runtime, load/sort_by_pinyin, filter/sort_by_pinyin,\n"
        << "       table/search_40k, filter/search_40k,\n"
        << "       table/en2cn, table/cn2en, translator/date\n";
    return 2;
}

}  // namespace
}  // namespace js
}  // namespace rime

int main(int argc, char** argv) {
    std::string case_name;
    std::string data_path;
    int repeat = 1000;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--case" && i + 1 < argc) {
            case_name = argv[++i];
        } else if (arg == "--data" && i + 1 < argc) {
            data_path = argv[++i];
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
        } else if (case_name == "table/search_40k") {
            const auto table = rime::js::GenerateShortTable(bench, 40000);
            result = rime::js::RunSearchTable(
                bench, case_name, table, 40000,
                static_cast<double>(std::filesystem::file_size(table)) /
                    rime::js::kMiB,
                0);
        } else if (case_name == "filter/search_40k") {
            const auto table = rime::js::GenerateShortTable(bench, 40000);
            result = rime::js::RunSearchTable(
                bench, case_name, table, 40000,
                static_cast<double>(std::filesystem::file_size(table)) /
                    rime::js::kMiB,
                repeat);
        } else if (case_name == "table/en2cn" || case_name == "table/cn2en") {
            if (data_path.empty()) {
                data_path = rime::js::DataFromEnvironment(
                    case_name == "table/en2cn" ? "RIME_JS_EN2CN_PATH"
                                               : "RIME_JS_CN2EN_PATH");
            }
            if (data_path.empty()) {
                std::cerr << "set --data or "
                          << (case_name == "table/en2cn" ? "RIME_JS_EN2CN_PATH"
                                                         : "RIME_JS_CN2EN_PATH")
                          << "\n";
                return 2;
            }
            const auto table = bench.dir / "dictionary.tsv";
            size_t rows = 0;
            double table_mib = 0;
            if (!rime::js::FlipDictionary(data_path, table, &rows,
                                          &table_mib)) {
                std::cerr << "cannot read " << data_path << "\n";
                return 2;
            }
            result = rime::js::RunSearchTable(bench, case_name, table, rows,
                                              table_mib, 0);
        } else if (case_name == "translator/date") {
            result = rime::js::RunTranslatorDate(bench, repeat);
        } else {
            std::cerr << "unknown case: " << case_name << "\n";
            return rime::js::Usage();
        }
    }

    rime::js::PrintJson(result);
    return 0;
}
