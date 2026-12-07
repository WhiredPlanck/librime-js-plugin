#include <gtest/gtest.h>
#include <rime_api.h>

#include <filesystem>
#include <string>

namespace {

// The gears need a deployed rime service to build an engine, but nothing here
// reads rime data, so an empty directory is enough.
RimeTraits g_traits;
std::string g_data_dir;

class RimeEnvironment : public testing::Environment {
public:
    void SetUp() override {
        std::error_code error;
        const auto dir =
            std::filesystem::temp_directory_path(error) / "rime-js-test-env";
        std::filesystem::create_directories(dir, error);
        g_data_dir = dir.string();

        RIME_STRUCT(RimeTraits, traits);
        traits.shared_data_dir = g_data_dir.c_str();
        traits.user_data_dir = g_data_dir.c_str();
        traits.prebuilt_data_dir = g_data_dir.c_str();
        traits.staging_dir = g_data_dir.c_str();
        traits.app_name = "rime.js.test";
        g_traits = traits;
        // setup() only prepares the deployer; initialize() is what registers
        // the core components an engine needs, through the public C API.
        rime_get_api()->setup(&g_traits);
        rime_get_api()->initialize(&g_traits);
    }

    void TearDown() override { rime_get_api()->finalize(); }
};

}  // namespace

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    testing::AddGlobalTestEnvironment(new RimeEnvironment);
    return RUN_ALL_TESTS();
}
