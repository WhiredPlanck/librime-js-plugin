#pragma once

#include <optional>
#include <string>

#include <rime/common.h>

namespace rime {

class Config;

namespace js {
namespace compat {

struct SchemaSnapshot {
    std::string schema_id;
    std::string schema_name;
    std::string select_keys;
    int page_size = 5;
    bool page_down_cycle = false;
    an<Config> config;
};

// Reads a deployed schema or dot-prefixed config into an independent config
// tree. Missing or unreadable deployed configs return null.
std::optional<SchemaSnapshot> OpenSchemaSnapshot(const std::string& schema_id);

struct ConfigFile {
    path file;
    an<Config> config;
};

// Opens a YAML config file. A relative path is resolved under user_data_dir;
// a missing file starts as an empty config; a malformed file throws.
ConfigFile OpenConfigFile(const std::string& file);

// Writes the config through a temporary file in the same directory and
// replaces the target. Returns false when the write cannot be completed.
bool SaveConfigFile(Config& config, const path& file);

}  // namespace compat
}  // namespace js
}  // namespace rime
