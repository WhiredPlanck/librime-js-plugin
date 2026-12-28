#pragma once

#include <memory>
#include <string>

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
// Encodes a user code written as space-separated syllables into dictionary
// syllable ids. An empty result means the code is not made of syllables the
// dictionary knows.
Code EncodeDictionaryCode(const an<Dictionary>& dictionary,
                          const std::string& custom_code);
std::unique_ptr<Projection> MakeProjection(an<ConfigList> rules);
void ApplySchema(Engine* engine, const std::string& schema_id);

}  // namespace compat
}  // namespace js
}  // namespace rime
