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

TEST_F(GearTest, RimeModuleMembersAreCallable) {
    // One table, one case: every member the rime module exposes is called
    // once and its result type checked. A binding that disappears or starts
    // returning something else fails here instead of in a user's schema.
    WriteModule("contract_translator", R"(
        export function create({ engine }) {
            const context = engine.context;
            const schema = engine.schema;
            const config = schema.config;
            return {
                *translate() {
                    const failures = [];

                    // [name, call, accepted types]
                    const cases = [
                        // Schema: plain properties read when wrapped.
                        ["schema.schemaId", () => schema.schemaId, "string"],
                        ["schema.schemaName", () => schema.schemaName, "string"],
                        ["schema.pageSize", () => schema.pageSize, "number"],
                        ["schema.selectKeys", () => schema.selectKeys, "string"],
                        ["schema.config", () => schema.config, "object"],

                        // Config getters answer undefined when the path is
                        // absent, so both types are correct for a missing key.
                        ["config.getBool", () => config.getBool("smoke/missing"), "boolean", "undefined"],
                        ["config.getInt", () => config.getInt("smoke/missing"), "number", "undefined"],
                        ["config.getDouble", () => config.getDouble("smoke/missing"), "number", "undefined"],
                        ["config.getString", () => config.getString("smoke/missing"), "string", "undefined"],
                        ["config.getListSize", () => config.getListSize("smoke/missing"), "number"],
                        ["config.isNull", () => config.isNull("smoke/missing"), "boolean"],
                        ["config.isValue", () => config.isValue("smoke/missing"), "boolean"],
                        ["config.isList", () => config.isList("smoke/missing"), "boolean"],
                        ["config.isMap", () => config.isMap("smoke/missing"), "boolean"],

                        // Reads on a fresh composition.
                        ["context.commit", () => context.commit(), "boolean"],
                        ["context.getCommitText", () => context.getCommitText(), "string"],
                        ["context.getPreedit", () => context.getPreedit(), "object"],
                        ["context.isComposing", () => context.isComposing(), "boolean"],
                        ["context.hasMenu", () => context.hasMenu(), "boolean"],
                        ["context.getSelectedCandidate", () => context.getSelectedCandidate(), "object"],
                        ["context.getOption", () => context.getOption("smoke_option"), "boolean"],
                        ["context.getProperty", () => context.getProperty("smoke_prop"), "string"],
                        ["engine.context", () => engine.context, "object"],
                        ["engine.schema", () => engine.schema, "object"],

                        // Mutations, after the reads.
                        ["context.pushInput", () => context.pushInput("ab"), "boolean"],
                        ["context.popInput", () => context.popInput(), "boolean"],
                        ["context.deleteInput", () => context.deleteInput(), "boolean"],
                        ["context.select", () => context.select(0), "boolean"],
                        ["context.highlight", () => context.highlight(0), "boolean"],
                        ["context.confirmCurrentSelection", () => context.confirmCurrentSelection(), "boolean"],
                        ["context.deleteCurrentSelection", () => context.deleteCurrentSelection(), "boolean"],
                        ["context.reopenPreviousSelection", () => context.reopenPreviousSelection(), "boolean"],
                        ["context.setOption", () => context.setOption("smoke_option", true), "undefined"],
                        ["context.setProperty", () => context.setProperty("smoke_prop", "v"), "undefined"],
                        ["context.clear", () => context.clear(), "undefined"],
                        ["config.setBool", () => config.setBool("smoke/a", true), "boolean"],
                        ["config.setInt", () => config.setInt("smoke/b", 1), "boolean"],
                        ["config.setDouble", () => config.setDouble("smoke/c", 1.5), "boolean"],
                        ["config.setString", () => config.setString("smoke/d", "x"), "boolean"],
                        ["engine.commitText", () => engine.commitText("smoke"), "undefined"],
                        ["engine.processKey", () => engine.processKey("a"), "boolean"],
                    ];

                    for (const [name, call, ...types] of cases) {
                        try {
                            const actual = typeof call();
                            if (!types.includes(actual)) {
                                failures.push(`${name} returned ${actual}, expected ${types.join(" or ")}`);
                            }
                        } catch (error) {
                            failures.push(`${name} threw: ${error.message}`);
                        }
                    }

                    // The four setters above must store the value they were
                    // given, not merely report success.
                    const roundTrips = [
                        ["smoke/a", config.getBool("smoke/a"), true],
                        ["smoke/b", config.getInt("smoke/b"), 1],
                        ["smoke/c", config.getDouble("smoke/c"), 1.5],
                        ["smoke/d", config.getString("smoke/d"), "x"],
                    ];
                    for (const [path, actual, expected] of roundTrips) {
                        if (actual !== expected) {
                            failures.push(`${path} read back as ${actual}`);
                        }
                    }

                    yield { text: failures.length ? failures.join("; ") : "ok" };
                },
            };
        })");

    JsTranslator translator(TicketFor("contract_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "the module failed to load";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "ok");
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
