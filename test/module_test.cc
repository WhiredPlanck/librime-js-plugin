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

#include <filesystem>
#include <fstream>

namespace {

using namespace rime;

class JsModuleTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Nothing here loads the module: the host does that before any test
        // runs. A merged build lists it in the default modules, a separate
        // build finds the plugin library, so the test only uses what the
        // registry already holds.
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
        std::error_code error;
        std::filesystem::remove_all(js_dir_, error);
    }

    std::filesystem::path js_dir_;
    the<Engine> engine_;
};

TEST_F(JsModuleTest, RegistersAllComponentTypes) {
    for (const char* name :
         {"js_translator", "js_filter", "js_processor", "js_segmentor"}) {
        EXPECT_TRUE(Registry::instance().Find(name) != nullptr)
            << "component not registered: " << name
            << " (was the module loaded?)";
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
