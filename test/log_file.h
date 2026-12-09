#pragma once

#include <rime/logging.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "process_id.h"

namespace rime {
namespace js {
namespace test {

// The newest log file this test process wrote; rime names log files after the
// app, timestamp and pid, and the gear tests use the app name "rime.js.test".
// Several test binaries can share a log directory when builds run in parallel,
// so only this process's files are considered.
inline std::filesystem::path NewestInfoLog() {
    const std::string pid = CurrentProcessId();
    const std::string suffix = ".INFO.log";
    std::filesystem::path newest;
    std::filesystem::file_time_type newest_time{};
    for (const auto& directory : GetLoggingDirectories()) {
        std::error_code error;
        for (const auto& entry :
             std::filesystem::directory_iterator(directory, error)) {
            const std::string name = entry.path().filename().string();
            if (name.rfind("rime.js.test.", 0) != 0 ||
                name.size() <= suffix.size() ||
                name.compare(name.size() - suffix.size(), suffix.size(),
                             suffix) != 0) {
                continue;
            }
            const size_t pid_end = name.size() - suffix.size();
            const size_t pid_start = name.rfind('.', pid_end - 1);
            if (pid_start == std::string::npos || pid_start + 1 >= pid_end ||
                name.compare(pid_start + 1, pid_end - pid_start - 1, pid) !=
                    0) {
                continue;
            }
            const auto time = entry.last_write_time(error);
            if (!error && (newest.empty() || time > newest_time)) {
                newest = entry.path();
                newest_time = time;
            }
        }
    }
    return newest;
}

inline std::string ReadFile(const std::filesystem::path& file) {
    std::ifstream stream(file);
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

// Whether the newest log mentions something; logging may be compiled out.
inline bool LogHas(const std::string& marker) {
#ifdef RIME_ENABLE_LOGGING
    const auto log = NewestInfoLog();
    return !log.empty() && ReadFile(log).find(marker) != std::string::npos;
#else
    return true;
#endif
}

}  // namespace test
}  // namespace js
}  // namespace rime
