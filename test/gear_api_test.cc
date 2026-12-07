#include <gtest/gtest.h>
#include <rime/context.h>
#include <rime/segmentation.h>

#include "gear/js_translator.h"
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

        export function create(info) {
            const { engine, name } = info;
            check(engine instanceof Engine, "engine type");
            check(engine.context instanceof Context, "context type");
            check(engine.schema instanceof Schema, "schema type");
            check(engine.schema.config instanceof Config, "config type");
            check(name === "typed_translator", "name comes from the schema");

            // The argument carries no aliases: the context and schema are
            // reachable only through the engine.
            check(info.context === undefined, "no context alias");
            check(info.schema === undefined, "no schema alias");

            // Absent keys read as undefined so a script can tell them apart
            // from a default value.
            check(engine.schema.config.getBool("missing/key") === undefined,
                  "absent bool");
            check(engine.schema.config.isNull("missing/key"), "absent is null");

            return { *translate() { yield { text: "types ok" }; } };
        })");

    JsTranslator translator(TicketFor("typed_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "types ok");
}

TEST_F(GearTest, ContextReportsCompositionState) {
    WriteModule("state_translator", R"(
        export function create({ engine }) {
            const context = engine.context;
            return {
                *translate() {
                    const preedit = context.getPreedit();
                    yield { text: `${context.isComposing()}:${preedit.caretPos}` };
                },
            };
        })");

    JsTranslator translator(TicketFor("state_translator"), host_);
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
