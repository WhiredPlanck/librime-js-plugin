#include "compat/config.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <rime/config.h>
#include <rime/service.h>
#include <rime_api.h>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace rime {
namespace js {
namespace compat {
namespace {

std::string ProcessId() {
#ifdef _WIN32
    return std::to_string(_getpid());
#else
    return std::to_string(getpid());
#endif
}

std::string TemporarySuffix() {
    static std::atomic<uint64_t> counter{0};
    const uint64_t stamp = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    return ProcessId() + "-" + std::to_string(stamp) + "-" +
           std::to_string(counter.fetch_add(1));
}

std::string ChildPath(const std::string& path, const std::string& key) {
    return path.empty() ? key : path + "/" + key;
}

std::vector<std::string> MapKeys(Config& source, const std::string& path) {
    RimeConfig handle = {};
    handle.ptr = &source;
    const RimeApi* api = rime_get_api();
    if (!api || !api->config_begin_map || !api->config_next ||
        !api->config_end) {
        throw std::runtime_error("rime has no config map iterator");
    }
    RimeConfigIterator iterator = {};
    if (!api->config_begin_map(&iterator, &handle, path.c_str())) {
        throw std::runtime_error("cannot enumerate the config map '" + path +
                                 "'");
    }
    std::vector<std::string> keys;
    while (api->config_next(&iterator)) {
        keys.emplace_back(iterator.key);
    }
    api->config_end(&iterator);
    return keys;
}

an<ConfigItem> CloneItem(Config& source,
                         const std::string& path,
                         const an<ConfigItem>& item) {
    if (!item) {
        return nullptr;
    }
    switch (item->type()) {
        case ConfigItem::kNull:
            return nullptr;
        case ConfigItem::kScalar:
            return New<ConfigValue>(As<ConfigValue>(item)->str());
        case ConfigItem::kList: {
            const an<ConfigList> list = As<ConfigList>(item);
            an<ConfigList> copy = New<ConfigList>();
            for (size_t index = 0; index < list->size(); ++index) {
                copy->Append(CloneItem(source, "", list->GetAt(index)));
            }
            return copy;
        }
        case ConfigItem::kMap: {
            const an<ConfigMap> map = As<ConfigMap>(item);
            an<ConfigMap> copy = New<ConfigMap>();
            // ConfigMap::begin/end are not exported from a shared rime, so
            // enumerate keys through the C API and read children directly by
            // key. Reading through path would split keys containing '/'.
            for (const std::string& key : MapKeys(source, path)) {
                copy->Set(key, CloneItem(source, ChildPath(path, key),
                                         map->Get(key)));
            }
            return copy;
        }
    }
    return nullptr;
}

bool IsWithin(const path& parent, const path& child) {
    auto parent_part = parent.begin();
    auto child_part = child.begin();
    for (; parent_part != parent.end(); ++parent_part, ++child_part) {
        if (child_part == child.end() || *parent_part != *child_part) {
            return false;
        }
    }
    return true;
}

path ResolveConfigFile(const std::string& file) {
    if (file.empty()) {
        throw std::runtime_error("configFile requires a file name");
    }
    const path given(file);
    const path user_data_dir = Service::instance().deployer().user_data_dir;
    if (given.is_absolute()) {
        return given;
    }
    std::error_code error;
    const path root = std::filesystem::weakly_canonical(user_data_dir, error);
    if (error) {
        throw std::runtime_error("cannot resolve the user data directory");
    }
    const path resolved =
        std::filesystem::weakly_canonical(user_data_dir / given, error);
    if (error || !IsWithin(root, resolved)) {
        throw std::runtime_error(
            "configFile path must stay inside the user data directory");
    }
    return user_data_dir / given;
}

bool ExistingRegularFile(const path& file) {
    std::error_code error;
    const bool exists = std::filesystem::exists(file, error);
    if (error) {
        throw std::runtime_error("cannot inspect config file '" +
                                 file.string() + "'");
    }
    if (!exists) {
        return false;
    }
    const bool regular = std::filesystem::is_regular_file(file, error);
    if (error || !regular) {
        throw std::runtime_error("config file '" + file.string() +
                                 "' is not a regular file");
    }
    return true;
}

path TemporaryPathFor(const path& file) {
    const path parent = file.parent_path();
    return (parent.empty() ? path(".") : parent) /
           (file.filename().string() + ".tmp." + TemporarySuffix());
}

}  // namespace

std::optional<SchemaSnapshot> OpenSchemaSnapshot(const std::string& schema_id) {
    if (schema_id.empty()) {
        return std::nullopt;
    }
    const bool dot_prefixed = schema_id.front() == '.';
    const char* component_name = dot_prefixed ? "config" : "schema";
    const std::string resource_id =
        dot_prefixed ? schema_id.substr(1) : schema_id;
    Config::Component* component = Config::Require(component_name);
    if (!component) {
        throw std::runtime_error("rime config components are not available");
    }
    std::unique_ptr<Config> loaded(component->Create(resource_id));
    if (!loaded || !loaded->GetMap("")) {
        return std::nullopt;
    }

    an<Config> snapshot = New<Config>();
    if (!snapshot->SetItem("", CloneItem(*loaded, "", *loaded))) {
        throw std::runtime_error("cannot copy the config for schema '" +
                                 schema_id + "'");
    }

    SchemaSnapshot result;
    result.schema_id = schema_id;
    if (!snapshot->GetString("schema/name", &result.schema_name)) {
        result.schema_name = schema_id;
    }
    snapshot->GetInt("menu/page_size", &result.page_size);
    if (result.page_size < 1) {
        result.page_size = 5;
    }
    snapshot->GetString("menu/alternative_select_keys", &result.select_keys);
    snapshot->GetBool("menu/page_down_cycle", &result.page_down_cycle);
    result.config = snapshot;
    return result;
}

ConfigFile OpenConfigFile(const std::string& file) {
    ConfigFile result;
    result.file = ResolveConfigFile(file);
    result.config = New<Config>();
    if (ExistingRegularFile(result.file) &&
        !result.config->LoadFromFile(result.file)) {
        throw std::runtime_error("cannot load config file '" + file + "'");
    }
    return result;
}

bool SaveConfigFile(Config& config, const path& file) {
    if (file.empty()) {
        return false;
    }
    const path temporary = TemporaryPathFor(file);
    if (!config.SaveToFile(temporary)) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return false;
    }
    std::error_code error;
    std::filesystem::rename(temporary, file, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return false;
    }
    return true;
}

}  // namespace compat
}  // namespace js
}  // namespace rime
