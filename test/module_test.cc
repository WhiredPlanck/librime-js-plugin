// Exercises the plugin's own registration path: the module is registered by
// the library, loaded by rime, and its components are then reached through the
// global registry the way a deployed schema reaches them.

#include <gtest/gtest.h>
#include <rime/engine.h>
#include <rime/registry.h>
#include <rime/segmentation.h>
#include <rime/service.h>
#include <rime/ticket.h>
#include <rime/translation.h>
#include <rime/translator.h>
#include <rime_api.h>

#include <filesystem>
#include <fstream>

namespace {

using namespace rime;

class JsModuleTest : public ::testing::Test {
protected:
    void SetUp() override {
        // The module is registered by the library's static initialiser. In a
        // merged build the process environment already loaded it; otherwise
        // this test loads it through the C API, which needs nothing rime does
        // not export.
        module_ = RimeFindModule("js");
        ASSERT_TRUE(module_) << "the plugin did not register its module";
        owned_ = Registry::instance().Find("js_translator") == nullptr;
        if (owned_) {
            ASSERT_TRUE(module_->initialize) << "the module has no initializer";
            module_->initialize();
        }

        // The module resolves component names under the user data directory,
        // which the test environment points at a scratch location.
        js_dir_ = Service::instance().deployer().user_data_dir / "js";
        std::error_code error;
        std::filesystem::create_directories(js_dir_, error);
        std::ofstream(js_dir_ / "module_test_translator.js")
            << "export function create() {\n"
               "    return { *translate() { yield { text: 'via registry' }; } "
               "};\n"
               "}\n";

        engine_.reset(Engine::Create());
    }

    void TearDown() override {
        engine_.reset();
        // Drops the module's runtime; components hold their own reference, so
        // this cannot pull it out from under a live component. Only unload it
        // when this test was the one that loaded it.
        if (owned_ && module_ && module_->finalize) {
            module_->finalize();
        }
        std::error_code error;
        std::filesystem::remove_all(js_dir_, error);
    }

    std::filesystem::path js_dir_;
    RimeModule* module_ = nullptr;
    bool owned_ = false;
    the<Engine> engine_;
};

TEST_F(JsModuleTest, RegistersAllComponentTypes) {
    for (const char* name :
         {"js_translator", "js_filter", "js_processor", "js_segmentor"}) {
        EXPECT_TRUE(Registry::instance().Find(name) != nullptr)
            << "component not registered: " << name;
    }
}

TEST_F(JsModuleTest, CreatesAWorkingComponent) {
    Translator::Component* component = Translator::Require("js_translator");
    ASSERT_TRUE(component);

    the<Translator> translator(
        component->Create(Ticket(engine_.get(), "module_test_translator")));
    ASSERT_TRUE(bool(translator));

    an<Translation> translation = translator->Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "via registry");
}

TEST_F(JsModuleTest, UnknownComponentIsDisabled) {
    Translator::Component* component = Translator::Require("js_translator");
    ASSERT_TRUE(component);

    the<Translator> translator(
        component->Create(Ticket(engine_.get(), "no_such_module")));
    ASSERT_TRUE(bool(translator));
    EXPECT_FALSE(translator->Query("x", Segment(0, 1)));
}

}  // namespace
