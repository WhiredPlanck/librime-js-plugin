#pragma once

#include <memory>
#include <string>
#include <vector>

#include <rime/common.h>

namespace rime {

class Opencc;

namespace js {
namespace compat {

// Resolves an OpenCC config name the way librime's simplifier does: a
// relative path is looked up under user_data_dir/opencc first and
// shared_data_dir/opencc second; an absolute path is used as given. A missing
// file or an old .ini config throws.
path ResolveOpenccConfig(const std::string& config,
                         const path& user_data_dir,
                         const path& shared_data_dir);

// Wraps rime's Opencc gear with the documented soft failure behavior: a config
// that exists but cannot be loaded logs through librime and converts nothing,
// leaving text unchanged and word conversion without forms.
class OpenccConverter {
public:
    explicit OpenccConverter(path config);
    ~OpenccConverter();

    OpenccConverter(const OpenccConverter&) = delete;
    OpenccConverter& operator=(const OpenccConverter&) = delete;

    bool ConvertText(const std::string& text, std::string* converted);
    bool ConvertWord(const std::string& text, std::vector<std::string>* forms);
    bool RandomConvertText(const std::string& text, std::string* converted);

private:
    an<Opencc> opencc_;
};

// Opens an OpenCC config from the current Rime data directories.
an<OpenccConverter> OpenOpencc(const std::string& config);

}  // namespace compat
}  // namespace js
}  // namespace rime
