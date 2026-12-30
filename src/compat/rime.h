#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <rime/common.h>  // for an<>
#include <rime/dict/vocabulary.h>

namespace rime {

class ConfigList;
class Dictionary;
class Engine;
class Projection;
class ReverseDb;
class UserDictionary;

namespace js {
namespace compat {

// Factories for the librime objects a script may open. They live here so the
// bindings only see the exported surface of rime, not its component classes.
an<Dictionary> OpenDictionary(const std::string& name);
an<Dictionary> OpenDictionary(Engine* engine, const std::string& name_space);
an<ReverseDb> OpenReverse(const std::string& name);
an<ReverseDb> OpenReverseFile(const std::string& file);
an<UserDictionary> OpenUserDictionary(const std::string& name);
an<UserDictionary> OpenUserDictionary(Engine* engine,
                                      const std::string& name_space);
// Opens the dictionary that supplies a user dictionary's syllabary when it is
// available; missing dictionaries are normal and leave the result null.
an<Dictionary> TryOpenDictionary(const std::string& name);
an<Dictionary> TryOpenDictionary(Engine* engine, const std::string& name_space);
// Maps canonical syllables to the dictionary's syllable ids once, so building
// many phrases does not rescan the table for every token.
class DictionaryCodec {
public:
    explicit DictionaryCodec(const an<Dictionary>& dictionary);
    Code Encode(const std::string& custom_code) const;

private:
    std::unordered_map<std::string, SyllableId> syllable_ids_;
};
// Decodes syllable ids through the dictionary's primary table.
std::vector<std::string> DecodeDictionaryCode(const an<Dictionary>& dictionary,
                                              const Code& code);
// The language component of a dictionary name: the part before the first
// non-leading dot, matching rime's naming rule without calling its unexported
// Language::get_language_component symbol.
std::string LanguageComponent(const std::string& name);
// The language name rime's Memory would bind to a namespace: the configured
// user dictionary name when enabled, otherwise the dictionary's language
// component.
std::string ResolveMemoryLanguage(Engine* engine,
                                  const std::string& name_space);
std::unique_ptr<Projection> MakeProjection(an<ConfigList> rules);
void ApplySchema(Engine* engine, const std::string& schema_id);

}  // namespace compat
}  // namespace js
}  // namespace rime
