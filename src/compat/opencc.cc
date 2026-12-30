#include "compat/opencc.h"

#include <filesystem>
#include <stdexcept>
#include <utility>

#include <rime/gear/opencc.h>
#include <rime/service.h>

namespace rime {
namespace js {
namespace compat {
namespace {

bool IsRegularFile(const path& file) {
    std::error_code error;
    return std::filesystem::is_regular_file(file, error);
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

void RejectOldConfig(const std::string& config, const path& file) {
    if (file.extension().string() != ".ini") {
        return;
    }
    throw std::runtime_error(
        "opencc config '" + config +
        "' is an old .ini config; OpenCC 1.0 JSON configs are required");
}

path FindConfig(const std::string& config,
                const path& user_data_dir,
                const path& shared_data_dir) {
    const path relative(config);
    if (relative.is_absolute()) {
        if (IsRegularFile(relative)) {
            return relative;
        }
        throw std::runtime_error("cannot find opencc config '" + config + "'");
    }

    for (const path& root : {user_data_dir, shared_data_dir}) {
        const path opencc_dir = root / "opencc";
        const path candidate = opencc_dir / relative;
        std::error_code error;
        const path canonical_root =
            std::filesystem::weakly_canonical(opencc_dir, error);
        if (error) {
            continue;
        }
        const path resolved =
            std::filesystem::weakly_canonical(candidate, error);
        if (error || !IsWithin(canonical_root, resolved)) {
            continue;
        }
        if (IsRegularFile(candidate)) {
            return candidate;
        }
    }
    throw std::runtime_error("cannot find opencc config '" + config + "'");
}

}  // namespace

path ResolveOpenccConfig(const std::string& config,
                         const path& user_data_dir,
                         const path& shared_data_dir) {
    if (config.empty()) {
        throw std::runtime_error("opencc requires a config file name");
    }
    const path file(config);
    RejectOldConfig(config, file);
    return FindConfig(config, user_data_dir, shared_data_dir);
}

OpenccConverter::OpenccConverter(path config) : opencc_(New<Opencc>(config)) {}

OpenccConverter::~OpenccConverter() = default;

bool OpenccConverter::ConvertText(const std::string& text,
                                  std::string* converted) {
    return opencc_->ConvertText(text, converted);
}

bool OpenccConverter::ConvertWord(const std::string& text,
                                  std::vector<std::string>* forms) {
    return opencc_->ConvertWord(text, forms);
}

bool OpenccConverter::RandomConvertText(const std::string& text,
                                        std::string* converted) {
    return opencc_->RandomConvertText(text, converted);
}

an<OpenccConverter> OpenOpencc(const std::string& config) {
    const Deployer& deployer = Service::instance().deployer();
    return New<OpenccConverter>(ResolveOpenccConfig(
        config, deployer.user_data_dir, deployer.shared_data_dir));
}

}  // namespace compat
}  // namespace js
}  // namespace rime
