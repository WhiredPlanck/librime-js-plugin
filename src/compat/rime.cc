#include "compat/rime.h"

#include <rime/algo/algebra.h>

#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <rime/config.h>
#include <rime/dict/dictionary.h>
#include <rime/engine.h>
#include <rime/dict/reverse_lookup_dictionary.h>
#include <rime/service.h>
#include <rime/dict/user_dictionary.h>
#include <rime/language.h>
#include <rime/schema.h>
#include <rime/ticket.h>

namespace rime {
namespace js {
namespace compat {
namespace {

// The component factories read the dictionary name from a schema. A tiny
// private schema is enough for a name-based lookup and keeps the component
// classes behind the host boundary.
Schema MakeSchema(const std::string& name,
                  const std::string& name_space,
                  const std::string& key) {
    auto* config = new Config;
    config->SetString(name_space + "/" + key, name.c_str());
    if (key == "dictionary") {
        config->SetString(name_space + "/prism", name.c_str());
    }
    return Schema(name, config);
}

// A namespace ticket reads every dictionary fact from the schema, the way a
// built-in gear does: dictionary, prism, packs, user_dict, db_class and
// enable_user_dict.
Ticket MakeTicket(Engine* engine, const std::string& name_space) {
    if (!engine) {
        throw std::runtime_error("opening a dictionary needs an engine");
    }
    Schema* schema = engine->schema();
    if (!schema) {
        throw std::runtime_error("the engine has no schema");
    }
    Ticket ticket;
    ticket.engine = engine;
    ticket.schema = schema;
    ticket.name_space = name_space;
    ticket.klass = "translator";
    return ticket;
}

}  // namespace

an<Dictionary> OpenDictionary(const std::string& name) {
    Schema schema = MakeSchema(name, "translator", "dictionary");
    Ticket ticket;
    ticket.schema = &schema;
    ticket.name_space = "translator";
    ticket.klass = "translator";
    auto* component = Dictionary::Require("dictionary");
    if (!component) {
        throw std::runtime_error("dictionary lookup is not available");
    }
    an<Dictionary> dictionary(component->Create(ticket));
    if (!dictionary) {
        throw std::runtime_error("cannot open the dictionary '" + name + "'");
    }
    if (!dictionary->Load()) {
        throw std::runtime_error("cannot load the dictionary '" + name + "'");
    }
    return dictionary;
}

an<Dictionary> OpenDictionary(Engine* engine, const std::string& name_space) {
    auto* component = Dictionary::Require("dictionary");
    if (!component) {
        throw std::runtime_error("dictionary lookup is not available");
    }
    an<Dictionary> dictionary(
        component->Create(MakeTicket(engine, name_space)));
    if (!dictionary) {
        throw std::runtime_error("cannot open the dictionary in namespace '" +
                                 name_space + "'");
    }
    if (!dictionary->Load()) {
        throw std::runtime_error("cannot load the dictionary in namespace '" +
                                 name_space + "'");
    }
    return dictionary;
}

an<Dictionary> TryOpenDictionary(const std::string& name) {
    if (name.empty()) {
        return nullptr;
    }
    try {
        return OpenDictionary(name);
    } catch (const std::exception&) {
        return nullptr;
    }
}

an<Dictionary> TryOpenDictionary(Engine* engine,
                                 const std::string& name_space) {
    if (!engine) {
        return nullptr;
    }
    Schema* schema = engine->schema();
    if (!schema || !schema->config()) {
        return nullptr;
    }
    std::string name;
    if (!schema->config()->GetString(name_space + "/dictionary", &name) ||
        name.empty()) {
        return nullptr;
    }
    try {
        return OpenDictionary(engine, name_space);
    } catch (const std::exception&) {
        return nullptr;
    }
}

DictionaryCodec::DictionaryCodec(const an<Dictionary>& dictionary) {
    if (!dictionary || !dictionary->primary_table()) {
        return;
    }
    const an<Table>& table = dictionary->primary_table();
    const auto* metadata = table->metadata();
    if (!metadata) {
        return;
    }
    // Prism::GetValue returns a spelling id, not a syllable id; the table's
    // syllabary is the exported way to map a canonical syllable to its id.
    syllable_ids_.reserve(metadata->num_syllables);
    for (uint32_t id = 0; id < metadata->num_syllables; ++id) {
        std::string syllable = table->GetSyllableById(static_cast<int>(id));
        if (!syllable.empty()) {
            syllable_ids_.emplace(std::move(syllable),
                                  static_cast<SyllableId>(id));
        }
    }
}

Code DictionaryCodec::Encode(const std::string& custom_code) const {
    if (syllable_ids_.empty()) {
        return {};
    }
    Code code;
    std::istringstream stream(custom_code);
    std::string token;
    while (stream >> token) {
        const auto found = syllable_ids_.find(token);
        if (found == syllable_ids_.end()) {
            return {};
        }
        code.push_back(found->second);
    }
    return code;
}

std::vector<std::string> DecodeDictionaryCode(const an<Dictionary>& dictionary,
                                              const Code& code) {
    if (!dictionary) {
        return {};
    }
    std::vector<std::string> result;
    if (!dictionary->Decode(code, &result)) {
        return {};
    }
    return result;
}

std::string LanguageComponent(const std::string& name) {
    const size_t dot = name.find('.');
    if (dot != std::string::npos && dot != 0) {
        return name.substr(0, dot);
    }
    return name;
}

std::string ResolveMemoryLanguage(Engine* engine,
                                  const std::string& name_space) {
    if (!engine) {
        throw std::runtime_error("dictionary needs an engine");
    }
    Schema* schema = engine->schema();
    if (!schema || !schema->config()) {
        throw std::runtime_error("the engine has no schema");
    }
    Config* config = schema->config();
    bool enable_user_dict = true;
    config->GetBool(name_space + "/enable_user_dict", &enable_user_dict);
    std::string dict_name;
    config->GetString(name_space + "/dictionary", &dict_name);
    if (enable_user_dict) {
        std::string user_dict_name;
        if (config->GetString(name_space + "/user_dict", &user_dict_name)) {
            return user_dict_name;
        }
    }
    return LanguageComponent(dict_name);
}

an<ReverseDb> OpenReverse(const std::string& name) {
    // ReverseLookupDictionary is not exported from rime.dll, but ReverseDb
    // is. Open the same deployed file through the public path fields.
    const Deployer& deployer = Service::instance().deployer();
    for (const path& root :
         {deployer.staging_dir, deployer.prebuilt_data_dir}) {
        an<ReverseDb> reverse = New<ReverseDb>(root / (name + ".reverse.bin"));
        if (reverse->Load()) {
            return reverse;
        }
    }
    throw std::runtime_error("cannot load the reverse dictionary '" + name +
                             "'");
}

an<ReverseDb> OpenReverseFile(const std::string& file) {
    // The Lua plugin's ReverseDb(file) reads a file the schema ships, not a
    // deployed dictionary. A relative name is looked up in the user data
    // directory first and the shared one second; an absolute path is used as
    // given.
    const Deployer& deployer = Service::instance().deployer();
    const path relative(file);
    std::vector<path> candidates;
    if (relative.is_absolute()) {
        candidates.push_back(relative);
    } else {
        candidates.push_back(deployer.user_data_dir / relative);
        candidates.push_back(deployer.shared_data_dir / relative);
    }
    for (const path& candidate : candidates) {
        an<ReverseDb> reverse = New<ReverseDb>(candidate);
        if (reverse->Load()) {
            return reverse;
        }
    }
    throw std::runtime_error("cannot load the reverse dictionary file '" +
                             file + "'");
}

an<UserDictionary> OpenUserDictionary(const std::string& name) {
    Schema schema = MakeSchema(name, "translator", "dictionary");
    Ticket ticket;
    ticket.schema = &schema;
    ticket.name_space = "translator";
    ticket.klass = "translator";
    auto* component = UserDictionary::Require("user_dictionary");
    if (!component) {
        throw std::runtime_error("user dictionary is not available");
    }
    an<UserDictionary> user(component->Create(ticket));
    if (!user) {
        throw std::runtime_error("cannot open the user dictionary '" + name +
                                 "'");
    }
    if (!user->Load()) {
        throw std::runtime_error("cannot load the user dictionary '" + name +
                                 "'");
    }
    return user;
}

an<UserDictionary> OpenUserDictionary(Engine* engine,
                                      const std::string& name_space) {
    auto* component = UserDictionary::Require("user_dictionary");
    if (!component) {
        throw std::runtime_error("user dictionary is not available");
    }
    an<UserDictionary> user(component->Create(MakeTicket(engine, name_space)));
    if (!user) {
        throw std::runtime_error(
            "cannot open the user dictionary in namespace '" + name_space +
            "'");
    }
    if (!user->Load()) {
        throw std::runtime_error(
            "cannot load the user dictionary in namespace '" + name_space +
            "'");
    }
    return user;
}

void ApplySchema(Engine* engine, const std::string& schema_id) {
    if (!engine) {
        throw std::runtime_error("applySchema needs an engine");
    }
#if defined(_WIN32) && defined(RIME_IMPORTS)
    // rime.dll does not export Schema(string); a separately linked Windows
    // plugin cannot construct the schema. The merged plugin is built without
    // RIME_IMPORTS and keeps the feature.
    throw std::runtime_error(
        "applySchema is not available in a separately linked Windows build");
#else
    engine->ApplySchema(new Schema(schema_id));
#endif
}

std::unique_ptr<Projection> MakeProjection(an<ConfigList> rules) {
    auto projection = std::make_unique<Projection>();
    if (!projection->Load(std::move(rules))) {
        throw std::runtime_error("projection() could not read its rules");
    }
    return projection;
}

}  // namespace compat
}  // namespace js
}  // namespace rime
