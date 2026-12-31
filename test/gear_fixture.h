#pragma once

#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/common.h>
#include <rime/config.h>
#include <rime/dict/vocabulary.h>
#include <rime/engine.h>
#include <rime/gear/translator_commons.h>
#include <rime/ticket.h>
#include <rime/translation.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "host.h"
#include "process_id.h"

namespace rime {
namespace js {
namespace test {

// Gives each test an engine, a JavaScript host and a scratch directory that is
// searched for component modules.
class GearTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::error_code error;
        const auto stamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = std::filesystem::temp_directory_path(error) /
                     ("rime-js-test-" + CurrentProcessId() + "-" +
                      std::to_string(stamp) + "-" + std::to_string(counter_++));
        std::filesystem::remove_all(directory_, error);
        std::filesystem::create_directories(directory_ / "js", error);

        // The engine needs the core components, which the process-wide
        // environment registers through the public C API.
        engine_.reset(Engine::Create());
        host_ = std::make_shared<Host>();
        host_->runtime()->SetSearchPaths({directory_ / "js"});
    }

    void TearDown() override {
        // The host must go first: gears hold JS values owned by its runtime.
        host_.reset();
        engine_.reset();
        std::error_code error;
        std::filesystem::remove_all(directory_, error);
    }

    void WriteModule(const std::string& name, const std::string& source) {
        WriteFile(directory_ / "js" / (name + ".js"), source);
    }

    void WriteFile(const std::filesystem::path& file,
                   const std::string& source) {
        std::error_code error;
        std::filesystem::create_directories(file.parent_path(), error);
        std::ofstream stream(file, std::ios::binary);
        stream << source;
    }

    Ticket TicketFor(const std::string& name) const {
        // Let rime split "module[@alias]" the same way it does for a schema.
        return Ticket(engine_.get(), "", name);
    }

    the<Engine> engine_;
    an<Host> host_;
    std::filesystem::path directory_;

private:
    static int counter_;
};

inline int GearTest::counter_ = 0;

// Config::SetBool is not exported by rime.dll on Windows. The string setter
// stores the same scalar and stays on the exported Windows ABI boundary.
inline bool SetConfigBool(Config* config, const std::string& path, bool value) {
    return config->SetString(path, value ? "true" : "false");
}

inline std::vector<std::string> Texts(an<Translation> translation) {
    std::vector<std::string> texts;
    while (translation && !translation->exhausted()) {
        if (const an<Candidate> candidate = translation->Peek()) {
            texts.push_back(candidate->text());
        }
        translation->Next();
    }
    return texts;
}

inline std::vector<std::string> Comments(an<Translation> translation) {
    std::vector<std::string> comments;
    while (translation && !translation->exhausted()) {
        if (const an<Candidate> candidate = translation->Peek()) {
            comments.push_back(candidate->comment());
        }
        translation->Next();
    }
    return comments;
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

inline an<Phrase> PhraseWithVertices(const std::string& text,
                                     size_t start,
                                     size_t end,
                                     std::vector<size_t> vertices) {
    auto entry = New<DictEntry>();
    entry->text = text;
    auto phrase = New<Phrase>(nullptr, "phrase", start, end, entry);
    phrase->set_syllabifier(New<FixedSyllabifier>(std::move(vertices)));
    return phrase;
}

}  // namespace test
}  // namespace js
}  // namespace rime
