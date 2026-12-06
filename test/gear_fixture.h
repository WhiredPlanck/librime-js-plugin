#pragma once

#include <gtest/gtest.h>
#include <rime/common.h>
#include <rime/engine.h>
#include <rime/module.h>
#include <rime/ticket.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "host.h"

namespace rime {
namespace js {
namespace test {

// Gives each test an engine, a JavaScript host and a scratch directory that is
// searched for component modules.
class GearTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::error_code error;
        const auto stamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = std::filesystem::temp_directory_path(error) /
                     ("rime-quickjs-test-" + std::to_string(stamp) + "-" +
                      std::to_string(counter_++));
        std::filesystem::remove_all(directory_, error);
        std::filesystem::create_directories(directory_ / "js", error);

        // The engine needs the core components, in particular the config
        // component; the service loads them during initialisation.
        ModuleManager::instance().LoadModule(
            ModuleManager::instance().Find("core"));

        engine_.reset(Engine::Create());
        host_ = std::make_shared<Host>();
        host_->runtime()->SetSearchPaths({directory_ / "js"});
    }

    void TearDown() override {
        // The host must go first: gears hold JS values owned by its runtime.
        host_.reset();
        engine_.reset();
        std::error_code error;
        std::filesystem::remove_all(directory_, error);
    }

    void WriteModule(const std::string& name, const std::string& source) {
        WriteFile(directory_ / "js" / (name + ".js"), source);
    }

    void WriteFile(const std::filesystem::path& file,
                   const std::string& source) {
        std::error_code error;
        std::filesystem::create_directories(file.parent_path(), error);
        std::ofstream stream(file, std::ios::binary);
        stream << source;
    }

    Ticket TicketFor(const std::string& name) const {
        return Ticket(engine_.get(), name);
    }

    the<Engine> engine_;
    an<Host> host_;
    std::filesystem::path directory_;

private:
    static int counter_;
};

inline int GearTest::counter_ = 0;

}  // namespace test
}  // namespace js
}  // namespace rime
