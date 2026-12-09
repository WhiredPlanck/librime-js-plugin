#include "compat/rime.h"

#include <rime/algo/algebra.h>

#include <stdexcept>
#include <rime/config.h>
#include <rime/dict/dictionary.h>
#include <rime/engine.h>
#include <rime/dict/reverse_lookup_dictionary.h>
#include <rime/dict/user_dictionary.h>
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

}  // namespace

an<Dictionary> OpenDictionary(const std::string& name) {
    Schema schema = MakeSchema(name, "translator", "dictionary");
    Ticket ticket(&schema, "translator");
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

an<ReverseLookupDictionary> OpenReverse(const std::string& name) {
    Schema schema = MakeSchema(name, "reverse_lookup", "dictionary");
    Ticket ticket(&schema, "reverse_lookup");
    auto* component =
        ReverseLookupDictionary::Require("reverse_lookup_dictionary");
    if (!component) {
        throw std::runtime_error("reverse lookup is not available");
    }
    an<ReverseLookupDictionary> reverse(component->Create(ticket));
    if (!reverse) {
        throw std::runtime_error("cannot open the reverse dictionary '" + name +
                                 "'");
    }
    if (!reverse->Load()) {
        throw std::runtime_error("cannot load the reverse dictionary '" + name +
                                 "'");
    }
    return reverse;
}

an<UserDictionary> OpenUserDictionary(const std::string& name) {
    Schema schema = MakeSchema(name, "translator", "dictionary");
    Ticket ticket(&schema, "translator");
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

void ApplySchema(Engine* engine, const std::string& schema_id) {
    if (!engine) {
        throw std::runtime_error("applySchema needs an engine");
    }
    engine->ApplySchema(new Schema(schema_id));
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
