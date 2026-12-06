#include <gtest/gtest.h>
#include <rime/context.h>
#include <rime/segmentation.h>

#include "gear/quickjs_translator.h"
#include "gear_fixture.h"

namespace rime {
namespace js {
namespace test {
namespace {

TEST_F(GearTest, RimeModuleExportsTypes) {
    WriteModule("typed_translator", R"(
        import { Context, Config, Schema, Engine } from "rime";

        function check(condition, message) {
            if (!condition) throw new Error(message);
        }

        export function create(env) {
            check(env.engine instanceof Engine, "engine type");
            check(env.context instanceof Context, "context type");
            check(env.schema instanceof Schema, "schema type");
            check(env.schema.config instanceof Config, "config type");
            check(env.context === env.engine.context, "context alias");
            check(env.schema === env.engine.schema, "schema alias");

            // Absent keys read as undefined so a script can tell them apart
            // from a default value.
            check(env.schema.config.getBool("missing/key") === undefined,
                  "absent bool");
            check(env.schema.config.isNull("missing/key"), "absent is null");

            return { *translate() { yield { text: "types ok" }; } };
        })");

    QuickJSTranslator translator(TicketFor("typed_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "types ok");
}

TEST_F(GearTest, ContextReportsCompositionState) {
    WriteModule("state_translator", R"(
        export function create(env) {
            return {
                *translate() {
                    const preedit = env.context.getPreedit();
                    yield {
                        text: `${env.context.isComposing()}:${preedit.caretPos}`,
                    };
                },
            };
        })");

    QuickJSTranslator translator(TicketFor("state_translator"), host_);
    engine_->context()->PushInput("ab");
    an<Translation> translation = translator.Query("x", Segment(0, 2));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    // Composing with two characters puts the caret at the end.
    EXPECT_EQ(translation->Peek()->text(), "true:2");
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
