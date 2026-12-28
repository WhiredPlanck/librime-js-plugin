#pragma once

#include <gtest/gtest.h>
#include <rime/dict/prism.h>
#include <rime/dict/table.h>
#include <rime/dict/vocabulary.h>

#include <filesystem>
#include <iterator>
#include <string>

namespace rime {
namespace js {
namespace test {

// Build a prism and a table so tests read real compiled dictionaries rather
// than a stub.
inline void WritePrism(const std::filesystem::path& directory,
                       const std::string& name,
                       const Syllabary& syllabary) {
    Prism prism(directory / (name + ".prism.bin"));
    ASSERT_TRUE(prism.Build(syllabary));
    ASSERT_TRUE(prism.Save());
}

inline void WriteTable(const std::filesystem::path& directory,
                       const std::string& name,
                       const Syllabary& syllabary,
                       const std::string& syllable,
                       const std::string& text) {
    const auto found = syllabary.find(syllable);
    ASSERT_NE(found, syllabary.end());
    const auto id =
        static_cast<SyllableId>(std::distance(syllabary.begin(), found));
    Vocabulary vocabulary;
    ASSERT_TRUE(vocabulary.AddEntry(text, &id, 1, 1.0));
    Table table(directory / (name + ".table.bin"));
    ASSERT_TRUE(table.Build(syllabary, vocabulary, 1));
    ASSERT_TRUE(table.Save());
}

}  // namespace test
}  // namespace js
}  // namespace rime
