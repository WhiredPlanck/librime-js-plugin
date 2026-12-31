#include <gtest/gtest.h>
#include <rime/candidate.h>
#include <rime/config.h>
#include <rime/context.h>
#include <rime/dict/reverse_lookup_dictionary.h>
#include <rime/dict/vocabulary.h>
#include <rime/gear/translator_commons.h>
#include <rime/language.h>
#include <rime/key_event.h>
#include <rime/menu.h>
#include <rime/schema.h>
#include <rime/segmentation.h>
#include <rime/service.h>
#include <rime/translation.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "compat/opencc.h"
#include "compat/rime.h"
#include "dictionary_fixture.h"
#include "gear/js_filter.h"
#include "gear/js_processor.h"
#include "gear/js_translator.h"
#include "gear_fixture.h"
#include "log_file.h"

namespace rime {
namespace js {
namespace test {
namespace {

#ifdef RIME_JS_OPENCC_DICT_DIR
const std::filesystem::path kOpenccDictDir{RIME_JS_OPENCC_DICT_DIR};

void InstallOpenccConfig(const std::string& config,
                         const std::vector<std::string>& dictionaries) {
    const std::filesystem::path directory =
        std::filesystem::path(Service::instance().deployer().user_data_dir) /
        "opencc";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    ASSERT_FALSE(error) << error.message();
    std::vector<std::string> files{config};
    files.insert(files.end(), dictionaries.begin(), dictionaries.end());
    for (const std::string& name : files) {
        std::filesystem::copy_file(
            kOpenccDictDir / name, directory / name,
            std::filesystem::copy_options::overwrite_existing, error);
        ASSERT_FALSE(error) << name << ": " << error.message();
    }
}
#endif

void WriteRawFile(const std::filesystem::path& file, const std::string& text) {
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream stream(file, std::ios::binary);
    stream << text;
}

struct RemoveFileOnExit {
    std::filesystem::path file;
    ~RemoveFileOnExit() {
        std::error_code error;
        std::filesystem::remove(file, error);
    }
};

// A one-word reverse dictionary, so the file factory has a real file to read.
void WriteReverseDb(const std::filesystem::path& file) {
    const path location(file);
    ReverseDb reverse(location);
    Syllabary syllables{"ni"};
    Vocabulary vocabulary;
    const SyllableId code = 0;
    ASSERT_TRUE(vocabulary.AddEntry("\xe4\xbd\xa0", &code, 1, 1.0));
    ReverseLookupTable stems;
    ASSERT_TRUE(reverse.Build(nullptr, syllables, vocabulary, stems, 0));
    ASSERT_TRUE(reverse.Save());
}

Segment MakeSelectableSegment(size_t start,
                              size_t end,
                              const std::string& input,
                              const std::string& text) {
    Segment segment(start, end);
    segment.status = Segment::kGuess;
    segment.menu = New<Menu>();
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>(input, start, end, text));
    segment.menu->AddTranslation(source);
    segment.menu->Prepare(1);
    return segment;
}

TEST_F(GearTest, RimeModuleExportsTypes) {
    WriteModule("typed_translator", R"(
        import {
            Context, Config, ConfigFile, Schema, Engine, Candidate, Segment,
            Composition, Subscription, Dictionary, Reverse, Store,
            ComponentData, UserDictionary, Projection, Opencc, KeyModifier,
            apiVersion, parseKey, getInstallationId, version, userDataDir,
            sharedDataDir, userId, syncDir, distribution, reverse, reverseFile,
            store, componentData, dictionary, userDictionary, projection,
            opencc, schema, configFile,
        } from "rime";

        function check(condition, message) {
            if (!condition) throw new Error(message);
        }

        export function create(info) {
            const { engine, name, namespace } = info;
            check(engine instanceof Engine, "engine type");
            check(engine.context instanceof Context, "context type");
            check(engine.schema instanceof Schema, "schema type");
            check(engine.schema.config instanceof Config, "config type");
            check(typeof Composition === "function", "composition type");
            check(engine.context.composition instanceof Composition,
                  "composition instance");
            check(typeof engine.applySchema === "function", "schema switch");
            check(name === "typed_translator", "name comes from the schema");
            check(namespace === name, "namespace defaults to the name");

            // The argument carries no aliases: the context and schema are
            // reachable only through the engine.
            check(info.context === undefined, "no context alias");
            check(info.schema === undefined, "no schema alias");

            // Absent keys read as undefined so a script can tell them apart
            // from a default value.
            check(engine.schema.config.getBool("missing/key") === undefined,
                  "absent bool");
            check(engine.schema.config.isNull("missing/key"), "absent is null");

            check(apiVersion === 2, "api version");
            check(KeyModifier.Shift === 1, "shift modifier");
            check(KeyModifier.Control === 4, "control modifier");
            check(KeyModifier.Lock === 2, "lock modifier");
            check(KeyModifier.Alt === 8, "alt modifier");
            check(KeyModifier.Super === 1 << 26, "super modifier");
            check(KeyModifier.Hyper === 1 << 27, "hyper modifier");
            check(KeyModifier.Meta === 1 << 28, "meta modifier");
            check(KeyModifier.Release === 1 << 30, "release modifier");
            check(Object.isFrozen(KeyModifier), "modifier table is frozen");
            const control = parseKey("Control+j");
            check(control && (control.modifier & KeyModifier.Control) !== 0,
                  "modifier table matches a parsed key");
            check(typeof getInstallationId === "function",
                  "installation id reader");
            check(typeof version === "string", "rime version");
            check(typeof userDataDir === "string", "user data dir");
            check(typeof sharedDataDir === "string", "shared data dir");
            check(typeof userId === "string", "user id");
            check(typeof syncDir === "string", "sync dir");
            check(typeof distribution === "object", "distribution");
            check(typeof distribution.name === "string", "distribution name");
            check(typeof Candidate === "function", "candidate type");
            check(typeof Segment === "function", "segment type");
            check(typeof Subscription === "function", "subscription type");
            check(typeof Reverse === "function", "reverse type");
            check(typeof reverse === "function", "reverse factory");
            check(typeof reverseFile === "function", "reverse file factory");
            check(typeof Store === "function", "store type");
            check(typeof store === "function", "store factory");
            check(typeof ComponentData === "function", "component data type");
            check(typeof componentData === "function",
                  "component data factory");
            check(typeof Dictionary === "function", "dictionary type");
            check(typeof dictionary === "function", "dictionary factory");
            check(typeof UserDictionary === "function", "user dictionary type");
            check(typeof userDictionary === "function",
                  "user dictionary factory");
            check(typeof Projection === "function", "projection type");
            check(typeof projection === "function", "projection factory");
            check(typeof Opencc === "function", "opencc type");
            check(typeof opencc === "function", "opencc factory");
            check(typeof ConfigFile === "function", "config file type");
            check(typeof schema === "function", "schema factory");
            check(typeof configFile === "function", "config file factory");

            // The types are exported so instanceof works, never to be built.
            for (const type of [Context, Config, ConfigFile, Schema, Engine,
                                 Composition, UserDictionary, Projection,
                                 Opencc, ComponentData]) {
                let refused = false;
                try { new type(); } catch { refused = true; }
                check(refused, `${type.name} can be constructed`);
            }

            return { *translate() { yield { text: "types ok" }; } };
        })");

    JsTranslator translator(TicketFor("typed_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "types ok");
}

TEST_F(GearTest, GetInstallationIdReadsTheFileOnEveryCall) {
    const std::filesystem::path file =
        std::filesystem::path(Service::instance().deployer().user_data_dir) /
        "installation.yaml";
    std::error_code error;
    std::filesystem::remove(file, error);

    WriteModule("installation_id_probe", R"(
        import { getInstallationId } from "rime";
        export function create() {
            return {
                *translate() {
                    const id = getInstallationId();
                    yield { text: id === null ? "null" : id };
                },
            };
        })");
    auto read = [&]() -> std::string {
        JsTranslator translator(TicketFor("installation_id_probe"), host_);
        an<Translation> translation = translator.Query("x", Segment(0, 1));
        if (!translation || !translation->Peek()) {
            return "<missing>";
        }
        return translation->Peek()->text();
    };

    EXPECT_EQ(read(), "null");
    WriteFile(file, "installation_id: \"first-id\" # comment\n");
    EXPECT_EQ(read(), "first-id");
    WriteFile(file, "installation_id: 'second-id'\n");
    EXPECT_EQ(read(), "second-id");
    WriteFile(file, "installation_id: \"\"\n");
    EXPECT_EQ(read(), "null");
    WriteFile(file, "installation_id: [a]\n");
    EXPECT_EQ(read(), "null");
    WriteFile(file, "installation_id: [unclosed\n");
    EXPECT_EQ(read(), "null");
    std::filesystem::remove(file, error);
    EXPECT_EQ(read(), "null");
}

TEST_F(GearTest, SchemaFactoryReadsAnIndependentSnapshot) {
    const std::filesystem::path file =
        std::filesystem::path(Service::instance().deployer().staging_dir) /
        "schema_snapshot_probe.schema.yaml";
    RemoveFileOnExit cleanup{file};
    WriteFile(file, R"(
schema:
  schema_id: schema_snapshot_probe
  name: Snapshot Probe
menu:
  page_size: 8
  page_down_cycle: true
  alternative_select_keys: asdf
snapshot:
  enabled: true
  threshold: 3
  labels:
    - 你
    - 好
  nested:
    value: initial
)");

    WriteModule("schema_snapshot_probe", R"(
        import { schema, Schema, Config } from "rime";
        function check(condition, message) {
            if (!condition) throw new Error(message);
        }
        export function create() {
            return {
                *translate() {
                    const probe = schema("schema_snapshot_probe");
                    check(probe instanceof Schema, "schema instance");
                    check(probe.config instanceof Config, "config instance");
                    check(probe.schemaId === "schema_snapshot_probe", "id");
                    check(probe.schemaName === "Snapshot Probe", "name");
                    check(probe.pageSize === 8, "page size");
                    check(probe.pageDownCycle === true, "page down cycle");
                    check(probe.selectKeys === "asdf", "select keys");
                    check(probe.config.getBool("snapshot/enabled") === true,
                          "bool");
                    check(probe.config.getInt("snapshot/threshold") === 3,
                          "int");
                    check(probe.config.getString("snapshot/labels/@0") === "你",
                          "first label");
                    check(probe.config.getString("snapshot/labels/@1") === "好",
                          "second label");
                    check(probe.config.getString("snapshot/nested/value") ===
                          "initial", "nested value");
                    check(schema("schema_snapshot_missing") === null,
                          "missing schema");
                    let rejected = 0;
                    try { schema(); } catch (error) {
                        if (error instanceof TypeError) rejected++;
                    }
                    try { schema(""); } catch (error) {
                        if (error instanceof TypeError) rejected++;
                    }
                    check(rejected === 2, "bad arguments");
                    probe.config.setString("snapshot/nested/value", "changed");
                    probe.selectKeys = "12";
                    const fresh = schema("schema_snapshot_probe");
                    check(fresh instanceof Schema, "fresh instance");
                    check(fresh.config.getString("snapshot/nested/value") ===
                          "initial", "config snapshot isolation");
                    check(fresh.selectKeys === "asdf",
                          "select keys snapshot isolation");
                    yield { text: "schema snapshot ok" };
                },
            };
        })");

    JsTranslator translator(TicketFor("schema_snapshot_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "schema snapshot ok");
}

TEST_F(GearTest, DefaultSchemaSnapshotReadsDeployedDefault) {
    const auto& deployer = Service::instance().deployer();
    const std::filesystem::path file =
        std::filesystem::path(deployer.staging_dir) / "default.yaml";
    RemoveFileOnExit cleanup{file};
    WriteRawFile(file, R"(
schema:
  name: Default Probe
menu:
  page_size: 7
  page_down_cycle: true
  alternative_select_keys: zxcv
schema_list:
  - schema: luna_pinyin
  - schema: schema_snapshot_probe
)");
    engine_.reset();
    engine_.reset(Engine::Create());

    WriteModule("default_schema_probe", R"(
        import { schema, Schema, Config } from "rime";
        function check(condition, message) {
            if (!condition) throw new Error(message);
        }
        export function create({ engine }) {
            return {
                *translate() {
                    engine.schema.config.setString("snapshot_engine_marker",
                                                   "engine");
                    const defaults = schema(".default");
                    check(defaults instanceof Schema, "schema instance");
                    check(defaults.config instanceof Config, "config instance");
                    check(defaults.schemaId === ".default", "schema id");
                    check(defaults.schemaName === "Default Probe", "schema name");
                    check(defaults.pageSize === 7, "page size");
                    check(defaults.pageDownCycle === true, "page down cycle");
                    check(defaults.selectKeys === "zxcv", "select keys");
                    check(defaults.config.getListSize("schema_list") === 2,
                          "schema list size");
                    check(defaults.config.getString("schema_list/@0/schema") ===
                          "luna_pinyin", "first schema");
                    check(defaults.config.getString("schema_list/@1/schema") ===
                          "schema_snapshot_probe", "second schema");
                    defaults.config.setString("snapshot_engine_marker",
                                              "snapshot");
                    check(engine.schema.config.getString(
                              "snapshot_engine_marker") === "engine",
                          "snapshot does not affect engine");
                    yield { text: "default snapshot ok" };
                },
            };
        })");

    JsTranslator translator(TicketFor("default_schema_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "default snapshot ok");
}

TEST_F(GearTest, ConfigFileReadsMutatesAndSavesYaml) {
    const std::filesystem::path root =
        std::filesystem::path(Service::instance().deployer().user_data_dir);
    const std::filesystem::path existing = root / "config_file_probe.yaml";
    const std::filesystem::path relative =
        root / "config_file_relative_probe.yaml";
    const std::filesystem::path bad = root / "config_file_bad_probe.yaml";
    RemoveFileOnExit cleanup_existing{existing};
    RemoveFileOnExit cleanup_relative{relative};
    RemoveFileOnExit cleanup_bad{bad};
    WriteFile(existing, R"(
schemas:
  alpha:
    enabled: true
    weight: 3
labels:
  - 甲
  - 乙
comment: hello
)");
    WriteFile(bad, "broken: [unclosed\n");

    WriteModule("config_file_probe", R"(
        import { configFile, ConfigFile, Config, userDataDir } from "rime";
        function check(condition, message) {
            if (!condition) throw new Error(message);
        }
        export function create() {
            return {
                *translate() {
                    const path = `${userDataDir}/config_file_probe.yaml`;
                    const config = configFile(path);
                    check(config instanceof ConfigFile, "config file instance");
                    check(config instanceof Config, "inherits Config");
                    check(typeof config.save === "function", "save method");
                    check(config.getBool("schemas/alpha/enabled") === true,
                          "bool");
                    check(config.getInt("schemas/alpha/weight") === 3, "int");
                    check(config.getString("comment") === "hello", "string");
                    check(config.getListSize("labels") === 2, "list size");
                    check(config.getString("labels/@1") === "乙", "list value");
                    check(config.get("schemas").alpha.enabled === true,
                          "object value");
                    check(config.setBool("schemas/alpha/enabled", false),
                          "in-memory write");
                    const unsaved = configFile(path);
                    check(unsaved.getBool("schemas/alpha/enabled") === true,
                          "save is explicit");
                    check(config.save() === true, "save returns true");
                    const saved = configFile(path);
                    check(saved.getBool("schemas/alpha/enabled") === false,
                          "saved value");

                    const created = configFile("config_file_relative_probe.yaml");
                    check(created instanceof ConfigFile, "relative instance");
                    check(created.getString("note") === undefined,
                          "missing file starts empty");
                    check(created.setString("note", "created"), "set missing");
                    check(created.save() === true, "save creates file");
                    const reopened = configFile(
                        `${userDataDir}/config_file_relative_probe.yaml`);
                    check(reopened.getString("note") === "created",
                          "created file reads back");

                    let malformed = false;
                    try {
                        configFile(`${userDataDir}/config_file_bad_probe.yaml`);
                    } catch (error) {
                        malformed = error instanceof Error;
                    }
                    check(malformed, "malformed YAML throws");

                    let rejected = 0;
                    try { configFile(); } catch (error) {
                        if (error instanceof TypeError) rejected++;
                    }
                    try { configFile(""); } catch (error) {
                        if (error instanceof TypeError) rejected++;
                    }
                    check(rejected === 2, "bad arguments throw TypeError");

                    let directory = false;
                    try { configFile(userDataDir); } catch (error) {
                        directory = error instanceof Error;
                    }
                    check(directory, "directory path throws");

                    let escaped = false;
                    try {
                        configFile("../config_file_escape_probe.yaml");
                    } catch (error) {
                        escaped = String(error.message).includes(
                            "inside the user data directory");
                    }
                    check(escaped, "relative path stays in user data directory");

                    let tooLarge = false;
                    try {
                        config.set("oversized", new Array(65537));
                    } catch (error) {
                        tooLarge = error instanceof Error;
                    }
                    check(tooLarge, "oversized arrays are rejected");

                    const missingParent = configFile(
                        `${userDataDir}/config_file_missing_dir_probe/file.yaml`);
                    missingParent.setString("value", "x");
                    check(missingParent.save() === false,
                          "save reports a missing parent");
                    yield { text: "config file ok" };
                },
            };
        })");

    JsTranslator translator(TicketFor("config_file_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "config file ok");
}

TEST_F(GearTest, FactoryReceivesThePrescriptionNamespace) {
    // The engine's host is process-wide and searches the deployed user
    // directory, not this fixture's scratch directory.
    WriteFile(Service::instance().deployer().user_data_dir / "js" /
                  "namespace_probe.js",
              R"(
        export function create({ name, namespace }) {
            return {
                process(key) {
                    const matched = name === "namespace_probe" &&
                        namespace === "alias";
                    return matched ? "accepted" : "noop";
                },
            };
        })");

    // 'js_processor@module@alias': the alias becomes the namespace. The
    // engine splits the prescription once and the component factory splits it
    // again.
    Config* config = engine_->schema()->config();
    auto processors = New<ConfigList>();
    processors->Append(New<ConfigValue>("js_processor@namespace_probe@alias"));
    ASSERT_TRUE(config->SetItem("engine/processors", processors));
    engine_->ApplySchema(engine_->schema());

    EXPECT_TRUE(engine_->ProcessKey(KeyEvent("Control+Alt+p")));
}

TEST_F(GearTest, DictionaryAndReverseFailCleanly) {
    WriteModule("lookup_failure", R"(
        import { dictionary, reverse, reverseFile } from "rime";
        function refused(open) {
            try { open(); } catch (error) { return String(error).length > 0; }
            return false;
        }
        export function create() {
            const dict = refused(() => dictionary("missing_dictionary"));
            const rev = refused(() => reverse("missing_reverse"));
            const file = refused(() => reverseFile("missing.reverse.bin"));
            return { *translate() { yield { text: String(dict && rev && file) }; } };
        })");

    JsTranslator translator(TicketFor("lookup_failure"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true");
}

TEST_F(GearTest, DictionaryNamespaceReadsItsPrismAndPacks) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary phrase_syllabary{"ni"};
    WritePrism(deployer.staging_dir, "wanxiang_phrase", phrase_syllabary);
    WriteTable(deployer.staging_dir, "custom_phrase", phrase_syllabary, "ni",
               "你");

    const Syllabary syllabary{"ni", "hao"};
    WritePrism(deployer.staging_dir, "sbyp", syllabary);
    WriteTable(deployer.staging_dir, "sbpy", syllabary, "ni", "你");
    WriteTable(deployer.staging_dir, "sbpy.base", syllabary, "hao", "好");

    Config* config = engine_->schema()->config();
    // Wanxiang's custom_phrase section names a different prism.
    ASSERT_TRUE(config->SetString("custom_phrase/dictionary", "custom_phrase"));
    ASSERT_TRUE(config->SetString("custom_phrase/prism", "wanxiang_phrase"));
    // sbsrf's sbpy section shares its prism and loads packs.
    ASSERT_TRUE(config->SetString("translator/dictionary", "sbpy"));
    ASSERT_TRUE(config->SetString("translator/prism", "sbyp"));
    auto packs = New<ConfigList>();
    packs->Append(New<ConfigValue>("sbpy.base"));
    ASSERT_TRUE(config->SetItem("translator/packs", packs));

    WriteModule("namespace_dictionary", R"(
        import { dictionary } from "rime";
        export function create({ engine }) {
            const phrase = dictionary(
                engine, { namespace: "custom_phrase" });
            const translator = dictionary(engine);
            let nameFails = false;
            try { dictionary("sbpy"); } catch { nameFails = true; }
            return {
                *translate() {
                    const custom = phrase.lookup("ni");
                    const main = translator.lookup("ni");
                    const pack = translator.lookup("hao");
                    yield {
                        text: `${custom[0].text}:${main[0].text}:` +
                            `${pack[0].text}:${nameFails}`,
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("namespace_dictionary"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "你:你:好:true");
}

TEST_F(GearTest, DictionaryLookupExposesReadOnlyEntryMetadata) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"hao", "ni"};
    WritePrism(deployer.staging_dir, "metadata_dict", syllabary);
    WriteTable(deployer.staging_dir, "metadata_dict", syllabary, "ni", "你");

    WriteModule("dictionary_entry_metadata", R"(
        import { dictionary } from "rime";
        export function create() {
            const dict = dictionary("metadata_dict");
            const first = dict.lookup("ni")[0];
            const fields = [
                first.text,
                first.spellings.join("+"),
                String(first.commitCount),
                Number.isFinite(first.weight),
                !("remainingCodeLength" in first),
                !("qualityLength" in first),
            ].join("|");
            first.spellings.push("changed");
            const second = dict.lookup("ni")[0];
            return {
                *translate() {
                    yield { text: `${fields}|${second.spellings.join("+")}` };
                },
            };
        })");

    JsTranslator translator(TicketFor("dictionary_entry_metadata"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "你|ni|0|true|true|true|ni");
}

TEST_F(GearTest, UserDictionaryLookupExposesEntryMetadata) {
    WriteModule("user_dictionary_metadata", R"(
        import { userDictionary } from "rime";
        export function create() {
            const user = userDictionary("user_dictionary_metadata");
            const learned = user.learn(
                { text: "你好", customCode: "ni hao" });
            const entry = user.lookup("ni hao")[0];
            return {
                *translate() {
                    yield {
                        text: [
                            learned,
                            entry.text,
                            entry.spellings.join("+"),
                            String(entry.commitCount),
                            entry.customCode.trim(),
                            !("remainingCodeLength" in entry),
                        ].join("|"),
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("user_dictionary_metadata"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true|你好|ni+hao|1|ni hao|true");
}

TEST_F(GearTest, DictionaryCandidateBuildsNativePhrase) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"hao", "ni"};
    WritePrism(deployer.staging_dir, "metadata_candidate_dict", syllabary);
    WriteTable(deployer.staging_dir, "metadata_candidate_dict", syllabary, "ni",
               "你");

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("candidate_disabled/dictionary",
                                  "metadata_candidate_dict"));
    ASSERT_TRUE(config->SetString("candidate_disabled/prism",
                                  "metadata_candidate_dict"));
    ASSERT_TRUE(config->SetBool("candidate_disabled/enable_user_dict", false));
    ASSERT_TRUE(config->SetString("candidate_user/dictionary",
                                  "metadata_candidate_dict"));
    ASSERT_TRUE(
        config->SetString("candidate_user/prism", "metadata_candidate_dict"));
    ASSERT_TRUE(config->SetBool("candidate_user/enable_user_dict", true));
    ASSERT_TRUE(
        config->SetString("candidate_user/user_dict", "custom_meta_language"));

    WriteModule("dictionary_candidate_probe", R"(
        import { dictionary } from "rime";
        export function create({ engine }) {
            const disabled = dictionary(
                engine, { namespace: "candidate_disabled" });
            const user = dictionary(engine, { namespace: "candidate_user" });
            return {
                *translate() {
                    yield disabled.candidate({
                        text: "甲",
                        spellings: ["ni", "hao"],
                        comment: "c",
                        preedit: "p",
                        weight: -3.5,
                        commitCount: 2,
                        type: "probe",
                        quality: 0.25,
                    });
                    yield user.candidate({
                        text: "乙",
                        customCode: "ni hao ",
                        type: "probe2",
                        weight: 4,
                        commitCount: 5,
                    });
                },
            };
        })");

    Context* context = engine_->context();
    context->set_input("x");
    Segment segment(0, 1);
    JsTranslator translator(TicketFor("dictionary_candidate_probe"), host_);
    an<Translation> translation = translator.Query("x", segment);
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());

    const an<Candidate> first = translation->Peek();
    EXPECT_EQ(first->text(), "甲");
    EXPECT_EQ(first->comment(), "c");
    EXPECT_EQ(first->preedit(), "p");
    EXPECT_EQ(first->type(), "probe");
    EXPECT_DOUBLE_EQ(first->quality(), 0.25);
    const an<Phrase> first_phrase =
        As<Phrase>(Candidate::GetGenuineCandidate(first));
    ASSERT_TRUE(first_phrase);
    ASSERT_TRUE(first_phrase->language());
    EXPECT_EQ(first_phrase->language()->name(), "metadata_candidate_dict");
    EXPECT_EQ(first_phrase->entry().custom_code, "");
    ASSERT_EQ(first_phrase->entry().code.size(), 2u);
    EXPECT_EQ(first_phrase->entry().code[0], 1);
    EXPECT_EQ(first_phrase->entry().code[1], 0);
    EXPECT_DOUBLE_EQ(first_phrase->entry().weight, -3.5);
    EXPECT_EQ(first_phrase->entry().commit_count, 2);

    ASSERT_TRUE(translation->Next());
    ASSERT_TRUE(translation->Peek());
    const an<Candidate> second = translation->Peek();
    EXPECT_EQ(second->text(), "乙");
    EXPECT_EQ(second->type(), "probe2");
    const an<Phrase> second_phrase =
        As<Phrase>(Candidate::GetGenuineCandidate(second));
    ASSERT_TRUE(second_phrase);
    ASSERT_TRUE(second_phrase->language());
    EXPECT_EQ(second_phrase->language()->name(), "custom_meta_language");
    EXPECT_EQ(second_phrase->entry().custom_code, "ni hao ");
    ASSERT_EQ(second_phrase->entry().code.size(), 2u);
    EXPECT_EQ(second_phrase->entry().code[0], 1);
    EXPECT_EQ(second_phrase->entry().code[1], 0);
    EXPECT_DOUBLE_EQ(second_phrase->entry().weight, 4.0);
    EXPECT_EQ(second_phrase->entry().commit_count, 5);
}

TEST_F(GearTest, DictionaryCandidateValidatesItsSpec) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"ni"};
    WritePrism(deployer.staging_dir, "validation_dict", syllabary);
    WriteTable(deployer.staging_dir, "validation_dict", syllabary, "ni", "你");

    WriteModule("dictionary_candidate_validation", R"(
        import { dictionary } from "rime";

        function check(condition, message) {
            if (!condition) throw new Error(message);
        }

        function errorOf(call) {
            try {
                call();
                return "";
            } catch (error) {
                return error.message;
            }
        }

        export function create() {
            const dict = dictionary("validation_dict");
            check(errorOf(() => dict.candidate()) ===
                      "candidate requires a spec object",
                  "missing spec");
            check(errorOf(() => dict.candidate("x")) ===
                      "candidate() requires a spec object",
                  "non-object spec");
            check(errorOf(() => dict.candidate({})) ===
                      "candidate() requires a text string",
                  "missing text");
            check(errorOf(() => dict.candidate({ text: 1, spellings: ["ni"] })) ===
                      "candidate() requires a text string",
                  "non-string text");
            check(errorOf(() => dict.candidate({ text: "x" })) ===
                      "candidate() requires spellings or a customCode string",
                  "missing code");
            check(errorOf(() => dict.candidate({ text: "x", customCode: 1 })) ===
                      "customCode must be a string",
                  "non-string customCode");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: "ni" })) ===
                      "spellings must be an array of strings",
                  "non-array spellings");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: [] })) ===
                      "spellings must not be empty",
                  "empty spellings");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: [1] })) ===
                      "spellings must be non-empty strings without whitespace",
                  "non-string spelling");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: [""] })) ===
                      "spellings must be non-empty strings without whitespace",
                  "empty spelling");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni hao"] })) ===
                      "spellings must be non-empty strings without whitespace",
                  "whitespace spelling");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["unknown"] })) ===
                      "spellings must name syllables in the dictionary",
                  "unknown spelling");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni"], comment: 1 })) ===
                      "comment must be a string",
                  "non-string comment");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni"], type: 1 })) ===
                      "type must be a string",
                  "non-string type");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni"], quality: "1" })) ===
                      "quality must be a number",
                  "non-number quality");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni"], weight: "1" })) ===
                      "weight must be a number",
                  "non-number weight");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni"], commitCount: "1" })) ===
                      "commitCount must be a number",
                  "non-number commitCount");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni"], commitCount: -1 })) ===
                      "commitCount must be a non-negative integer",
                  "negative commitCount");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni"], commitCount: 1.5 })) ===
                      "commitCount must be a non-negative integer",
                  "fractional commitCount");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni"], start: -1 })) ===
                      "start must be an integer within the input",
                  "negative start");
            check(errorOf(() => dict.candidate(
                      { text: "x", spellings: ["ni"], start: 2, end: 1 })) ===
                      "candidate end must not come before its start",
                  "backwards range");

            const valid = dict.candidate({
                text: "x", spellings: ["ni"], customCode: "ni",
                comment: "c", preedit: "p", type: "t",
                quality: 0.5, weight: 2.5, commitCount: 3,
                start: 0, end: 1,
            });
            check(Object.isFrozen(valid), "output is frozen");
            check(Object.keys(valid).length === 0, "no enumerable fields");
            check(JSON.stringify(valid) === "{}", "no data fields");
            const codeOnly = dict.candidate({ text: "x", customCode: "ni" });
            check(Object.isFrozen(codeOnly), "customCode output is frozen");
            return {
                *translate() {
                    yield { text: "validated" };
                },
            };
        })");

    JsTranslator translator(TicketFor("dictionary_candidate_validation"),
                            host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "validated");
}

TEST_F(GearTest, CandidateKindPhraseAndDecodeMetadata) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"hao", "ni"};
    WritePrism(deployer.staging_dir, "view_meta_dict", syllabary);
    WriteTable(deployer.staging_dir, "view_meta_dict", syllabary, "ni", "你");

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("view_meta/dictionary", "view_meta_dict"));
    ASSERT_TRUE(config->SetString("view_meta/prism", "view_meta_dict"));
    ASSERT_TRUE(config->SetBool("view_meta/enable_user_dict", false));

    WriteModule("view_meta_candidate", R"(
        import { dictionary } from "rime";
        export function create({ engine }) {
            const dict = dictionary(engine, { namespace: "view_meta" });
            return {
                *translate() {
                    yield dict.candidate({
                        text: "词",
                        spellings: ["ni", "hao"],
                        comment: "c",
                        preedit: "p",
                        weight: -2.25,
                        commitCount: 3,
                        type: "probe",
                        quality: 0.5,
                    });
                    yield { text: "plain" };
                },
            };
        })");
    WriteModule("view_meta_filter", R"(
        import { dictionary } from "rime";
        function check(condition, message) {
            if (!condition) throw new Error(message);
        }
        export function create() {
            const dict = dictionary("view_meta_dict");
            return {
                *filter(translation) {
                    const results = [];
                    for (const candidate of translation) {
                        if (candidate.text === "词") {
                            check(candidate.kind === "phrase", "phrase kind");
                            const info = candidate.phrase;
                            check(info && info.language === "view_meta_dict",
                                  "phrase language");
                            check(info.weight === -2.25, "phrase weight");
                            check(info.commitCount === 3, "phrase commitCount");
                            check(Object.isFrozen(info), "metadata frozen");
                            check(candidate.genuine.kind === "phrase",
                                  "genuine kind");
                            const decoded = dict.decode(candidate);
                            check(decoded && decoded.join("+") === "ni+hao",
                                  "decode");
                            decoded.push("changed");
                            check(dict.decode(candidate).join("+") === "ni+hao",
                                  "decode copy");
                            const rewritten = candidate.with({
                                comment: "x", start: 0, end: 1,
                            });
                            check(rewritten.kind === "shadow", "shadow kind");
                            check(rewritten.phrase === null,
                                  "shadow phrase null");
                            check(rewritten.genuine.kind === "phrase",
                                  "shadow genuine kind");
                            check(rewritten.genuine.phrase.language ===
                                      "view_meta_dict",
                                  "shadow genuine phrase");
                            const json = rewritten.toJSON();
                            check(json.kind === undefined &&
                                      json.phrase === undefined,
                                  "toJSON excludes metadata");
                            check(dict.decode(rewritten).join("+") === "ni+hao",
                                  "decode unwraps genuine");
                            results.push("phrase");
                        } else {
                            check(candidate.kind === "simple", "simple kind");
                            check(candidate.phrase === null,
                                  "simple phrase null");
                            check(dict.decode(candidate) === null,
                                  "decode non-phrase null");
                            results.push("simple");
                        }
                    }
                    let refused = false;
                    try { dict.decode({ text: "x" }); }
                    catch (error) { refused = error instanceof TypeError; }
                    check(refused, "decode rejects non-view");
                    let missing = false;
                    try { dict.decode(); }
                    catch (error) { missing = error instanceof TypeError; }
                    check(missing, "decode requires argument");
                    yield { text: results.join("|") };
                },
            };
        })");

    Context* context = engine_->context();
    context->set_input("x");
    Segment segment(0, 1);
    JsTranslator translator(TicketFor("view_meta_candidate"), host_);
    an<Translation> source = translator.Query("x", segment);
    ASSERT_TRUE(source) << "module failed to load or threw";
    JsFilter filter(TicketFor("view_meta_filter"), host_);
    CandidateList candidates;
    an<Translation> filtered = filter.Apply(std::move(source), &candidates);
    ASSERT_TRUE(filtered) << "filter failed";
    ASSERT_TRUE(filtered->Peek());
    EXPECT_EQ(filtered->Peek()->text(), "phrase|simple");
}

TEST_F(GearTest, DictionaryCandidateLearnsThroughNativeMemory) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"hao", "ni"};
    WritePrism(deployer.staging_dir, "script_meta_dict", syllabary);
    WriteTable(deployer.staging_dir, "script_meta_dict", syllabary, "ni", "你");

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("english/dictionary", "script_meta_dict"));
    ASSERT_TRUE(config->SetString("english/prism", "script_meta_dict"));
    ASSERT_TRUE(config->SetString("english/user_dict", "script_meta_user"));
    ASSERT_TRUE(config->SetBool("english/enable_user_dict", true));

    WriteModule("dictionary_learnable_translator", R"(
        import { dictionary, userDictionary } from "rime";
        export function create({ engine }) {
            const script = engine.translator("script_translator",
                                             { namespace: "english" });
            const dict = dictionary(engine, { namespace: "english" });
            const user = userDictionary(engine, { namespace: "english" });
            return {
                script,
                *translate(input, segment) {
                    if (input === "flush") {
                        script.query("flush", segment, 1);
                        const found = user.lookup("ni hao");
                        yield {
                            text: `${found.length}:` +
                                  `${found[0] ? found[0].text : ""}`,
                        };
                        return;
                    }
                    yield dict.candidate({
                        text: "MetaWord",
                        spellings: ["ni", "hao"],
                        preedit: "MetaWord",
                        type: "english",
                    });
                },
            };
        })");

    JsTranslator translator(TicketFor("dictionary_learnable_translator"),
                            host_);
    Context* context = engine_->context();
    context->set_input("MetaWord");
    Segment segment(0, 8);
    segment.tags.insert("abc");
    an<Translation> translation = translator.Query("MetaWord", segment);
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    const an<Candidate> candidate = translation->Peek();
    const an<Phrase> phrase =
        As<Phrase>(Candidate::GetGenuineCandidate(candidate));
    ASSERT_TRUE(phrase);
    ASSERT_TRUE(phrase->language());
    EXPECT_EQ(phrase->language()->name(), "script_meta_user");
    segment.status = Segment::kConfirmed;
    segment.menu = New<Menu>();
    segment.menu->AddTranslation(translation);
    segment.menu->Prepare(1);

    std::string committed;
    engine_->sink().connect(
        [&committed](const string& text) { committed = text; });
    ASSERT_TRUE(context->composition().AddSegment(segment));
    ASSERT_TRUE(context->Commit());
    EXPECT_EQ(committed, "MetaWord");

    Segment flush_segment(0, 5);
    flush_segment.tags.insert("abc");
    an<Translation> flush = translator.Query("flush", flush_segment);
    ASSERT_TRUE(flush);
    ASSERT_TRUE(flush->Peek());
    EXPECT_EQ(flush->Peek()->text(), "1:MetaWord");
}

TEST_F(GearTest, UserDictionaryNamespaceReadsItsName) {
    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetItem("wanxiang_english/enable_user_dict",
                                New<ConfigValue>(true)));
    ASSERT_TRUE(
        config->SetString("wanxiang_english/dictionary", "wanxiang_english"));
    ASSERT_TRUE(config->SetString("wanxiang_english/user_dict", "en"));

    WriteModule("namespace_user_dictionary", R"(
        import { userDictionary } from "rime";
        export function create({ engine }) {
            const user = userDictionary(
                engine, { namespace: "wanxiang_english" });
            const learned = user.learn({ text: "你好", customCode: "ni hao" });
            return {
                *translate() {
                    const found = user.lookup("ni hao");
                    const forgot = user.forget(
                        { text: "你好", customCode: "ni hao" });
                    yield {
                        text: `${learned}:${found.length}:` +
                            `${found[0] && found[0].text}:${forgot}`,
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("namespace_user_dictionary"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true:1:你好:true");

    const std::filesystem::path user_data =
        Service::instance().deployer().user_data_dir;
    EXPECT_TRUE(std::filesystem::exists(user_data / "en.userdb"));
    EXPECT_FALSE(
        std::filesystem::exists(user_data / "wanxiang_english.userdb"));
}

TEST_F(GearTest, UserDictionaryNamespaceFallsBackToTheLanguageComponent) {
    Config* config = engine_->schema()->config();
    ASSERT_TRUE(
        config->SetItem("extended/enable_user_dict", New<ConfigValue>(true)));
    ASSERT_TRUE(config->SetString("extended/dictionary", "sbzr.extended"));

    WriteModule("fallback_user_dictionary", R"(
        import { userDictionary } from "rime";
        export function create({ engine }) {
            const user = userDictionary(engine, { namespace: "extended" });
            const learned = user.learn({ text: "你好", customCode: "ni hao" });
            return {
                *translate() {
                    yield { text: `${learned}:${user.lookup("ni hao").length}` };
                },
            };
        })");

    JsTranslator translator(TicketFor("fallback_user_dictionary"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true:1");

    const std::filesystem::path user_data =
        Service::instance().deployer().user_data_dir;
    EXPECT_TRUE(std::filesystem::exists(user_data / "sbzr.userdb"));
    EXPECT_FALSE(std::filesystem::exists(user_data / "sbzr.extended.userdb"));
}

TEST_F(GearTest, UserDictionaryNamespaceReadsItsDbClass) {
    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetItem("probe_class/enable_user_dict",
                                New<ConfigValue>(true)));
    ASSERT_TRUE(config->SetString("probe_class/dictionary", "main_dict"));
    ASSERT_TRUE(config->SetString("probe_class/user_dict", "probe_class"));
    ASSERT_TRUE(config->SetString("probe_class/db_class", "plain_userdb"));

    WriteModule("class_user_dictionary", R"(
        import { userDictionary } from "rime";
        export function create({ engine }) {
            const user = userDictionary(engine, { namespace: "probe_class" });
            const learned = user.learn({ text: "你好", customCode: "ni hao" });
            return {
                *translate() {
                    const found = user.lookup("ni hao");
                    yield { text: `${learned}:${found.length}` };
                },
            };
        })");

    JsTranslator translator(TicketFor("class_user_dictionary"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true:1");
    // plain_userdb is a text database, so the LevelDB directory must not exist.
    EXPECT_FALSE(std::filesystem::exists(
        Service::instance().deployer().user_data_dir / "probe_class.userdb"));
}

TEST_F(GearTest, UserDictionaryNamespaceHonoursTheEnableFlag) {
    Config* config = engine_->schema()->config();
    ASSERT_TRUE(
        config->SetItem("disabled/enable_user_dict", New<ConfigValue>(false)));
    ASSERT_TRUE(config->SetString("disabled/dictionary", "main_dict"));

    WriteModule("disabled_user_dictionary", R"(
        import { userDictionary } from "rime";
        export function create({ engine }) {
            let disabled = false;
            try { userDictionary(engine, { namespace: "disabled" }); }
            catch { disabled = true; }
            return { *translate() { yield { text: String(disabled) }; } };
        })");

    JsTranslator translator(TicketFor("disabled_user_dictionary"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true");
}

TEST_F(GearTest, ReverseFileReadsAFileFromTheUserDataDirectory) {
    const std::string name = "reverse_file_probe.db";
    WriteReverseDb(Service::instance().deployer().user_data_dir / name);
    WriteModule(
        "reverse_file_probe",
        "import { reverseFile } from \"rime\";\n"
        "export function create() {\n"
        "    const db = reverseFile(\"" +
            name +
            "\");\n"
            "    return {\n"
            "        *translate() {\n"
            "            const found = db.lookup(\"\xe4\xbd\xa0\");\n"
            "            const absent = db.lookup(\"absent\");\n"
            "            yield { text: `${found}:${absent === null}` };\n"
            "        },\n"
            "    };\n"
            "}\n");

    JsTranslator translator(TicketFor("reverse_file_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "ni:true");
}

TEST_F(GearTest, ReverseFileAcceptsAnAbsolutePath) {
    const std::filesystem::path file = directory_ / "absolute.db";
    WriteReverseDb(file);
    an<ReverseDb> db = compat::OpenReverseFile(file.string());
    std::string code;
    ASSERT_TRUE(db->Lookup("\xe4\xbd\xa0", &code));
    EXPECT_EQ(code, "ni");
}

TEST_F(GearTest, UserDictionaryWritesReachAnotherHandle) {
    WriteModule("user_dictionary_shared", R"(
        import { userDictionary } from "rime";
        export function create() {
            const first = userDictionary("user_dictionary_shared");
            const second = userDictionary("user_dictionary_shared");
            const learned = first.learn(
                { text: "你好", customCode: "ni hao" });
            const seenByFirst = first.lookup("ni hao").length;
            const seenBySecond = second.lookup("ni hao").length;
            const reloaded = second.reload();
            const afterReload = second.lookup("ni hao").length;
            const forgot = second.forget(
                { text: "你好", customCode: "ni hao" });
            const afterForget = first.lookup("ni hao").length;
            return {
                *translate() {
                    yield {
                        text: `${learned}:${seenByFirst}:${seenBySecond}:` +
                            `${reloaded}:${afterReload}:${forgot}:` +
                            `${afterForget}`,
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("user_dictionary_shared"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true:1:1:true:1:true:0");
}

TEST_F(GearTest, ProjectionAppliesRules) {
    WriteModule("projection_probe", R"(
        import { projection } from "rime";
        export function create() {
            const p = projection(["xlit/ABC/abc/"]);
            const applied = p.apply("ABC");
            const unchanged = p.apply("123");
            return {
                *translate() {
                    yield {
                        text: `${applied}:${unchanged === null}:${p.apply("A")}`,
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("projection_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "abc:true:a");
}

TEST_F(GearTest, OpenccResolvesConfigsInUserAndSharedData) {
    const path user = directory_ / "user";
    const path shared = directory_ / "shared";
    WriteRawFile(user / "opencc" / "both.json", "{}");
    WriteRawFile(shared / "opencc" / "both.json", "{}");
    WriteRawFile(shared / "opencc" / "shared.json", "{}");
    const path absolute = directory_ / "absolute.json";
    WriteRawFile(absolute, "{}");

    EXPECT_EQ(compat::ResolveOpenccConfig("both.json", user, shared),
              user / "opencc" / "both.json");
    EXPECT_EQ(compat::ResolveOpenccConfig("shared.json", user, shared),
              shared / "opencc" / "shared.json");
    EXPECT_EQ(compat::ResolveOpenccConfig(absolute.string(), user, shared),
              absolute);
    EXPECT_THROW(compat::ResolveOpenccConfig("missing.json", user, shared),
                 std::runtime_error);
    EXPECT_THROW(compat::ResolveOpenccConfig("legacy.ini", user, shared),
                 std::runtime_error);
    EXPECT_THROW(compat::ResolveOpenccConfig("", user, shared),
                 std::runtime_error);
    EXPECT_THROW(compat::ResolveOpenccConfig("../absolute.json", user, shared),
                 std::runtime_error);
}

#ifdef RIME_JS_OPENCC_DICT_DIR
TEST_F(GearTest, OpenccConvertsTextAndWords) {
    InstallOpenccConfig("t2s.json",
                        {"CJK_Compatibility_Ideographs.ocd2", "TSPhrases.ocd2",
                         "TSCharactersExt.ocd2", "TSCharacters.ocd2"});
    WriteModule("opencc_probe", R"(
        import { opencc, Opencc } from "rime";
        export function create() {
            const converter = opencc("t2s.json");
            const text = converter.convertText("電話號碼");
            const unchanged = converter.convertText("电话号码");
            const word = converter.convertWord("裡");
            const absent = converter.convertWord("abc");
            const random = converter.randomConvertText("電話號碼");
            const randomOk = random === "电话号码" || random === "電話號碼";
            return {
                *translate() {
                    yield {
                        text: `${converter instanceof Opencc}:${text}:` +
                            `${unchanged}:${word && word.join(",")}:` +
                            `${absent === null}:${randomOk}`,
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("opencc_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(),
              "true:电话号码:电话号码:里:true:true");
}

TEST_F(GearTest, OpenccAcceptsAnAbsoluteConfigPath) {
    an<compat::OpenccConverter> converter =
        compat::OpenOpencc((kOpenccDictDir / "t2s.json").string());
    std::string converted;
    ASSERT_TRUE(converter->ConvertText("電話號碼", &converted));
    EXPECT_EQ(converted, "电话号码");
}
#endif

TEST_F(GearTest, OpenccRejectsMissingAndOldConfigs) {
    WriteModule("opencc_failure_probe", R"(
        import { opencc } from "rime";
        function refused(open) {
            try { open(); } catch (error) { return String(error).length > 0; }
            return false;
        }
        export function create() {
            const missing = refused(() => opencc("missing.json"));
            const old = refused(() => opencc("legacy.ini"));
            const absent = refused(() => opencc());
            return {
                *translate() {
                    yield { text: String(missing && old && absent) };
                },
            };
        })");

    JsTranslator translator(TicketFor("opencc_failure_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true");
}

TEST_F(GearTest, OpenccBrokenConfigSoftDegrades) {
    const std::filesystem::path file =
        std::filesystem::path(Service::instance().deployer().user_data_dir) /
        "opencc" / "broken.json";
    WriteRawFile(file, "{ not json");
    WriteModule("opencc_broken_probe", R"(
        import { opencc } from "rime";
        export function create() {
            const converter = opencc("broken.json");
            const text = converter.convertText("裡");
            const word = converter.convertWord("裡");
            const random = converter.randomConvertText("裡");
            return {
                *translate() {
                    yield {
                        text: `${text}:${word === null}:${random}`,
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("opencc_broken_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "裡:true:裡");
    std::error_code error;
    std::filesystem::remove(file, error);
}

TEST_F(GearTest, UserDictionaryLearnsAndLooksUp) {
    WriteModule("user_dictionary_probe", R"(
        import { userDictionary } from "rime";
        export function create() {
            const user = userDictionary("user_dictionary_probe");
            const learned = user.learn({ text: "你好", customCode: "ni hao" });
            const found = user.lookup("ni hao");
            const forgot = user.forget({ text: "你好", customCode: "ni hao" });
            const after = user.lookup("ni hao");
            return {
                *translate() {
                    yield {
                        text: `${learned}:${found[0] && found[0].text}:${forgot}:${after.length}`,
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("user_dictionary_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true:你好:true:0");
}

TEST_F(GearTest, UserDictionaryCandidateValidatesItsSpec) {
    WriteModule("candidate_validation_probe", R"(
        import { userDictionary } from "rime";

        function check(condition, message) {
            if (!condition) throw new Error(message);
        }

        function errorOf(call) {
            try {
                call();
                return "";
            } catch (error) {
                return error.message;
            }
        }

        export function create() {
            const user = userDictionary("candidate_validation_probe");
            check(errorOf(() => user.candidate()) ===
                      "candidate requires a spec object",
                  "missing spec");
            check(errorOf(() => user.candidate("x")) ===
                      "candidate() requires a spec object",
                  "non-object spec");
            check(errorOf(() => user.candidate({})) ===
                      "candidate() requires a text string",
                  "missing text");
            check(errorOf(() => user.candidate({ text: 1, customCode: "x" })) ===
                      "candidate() requires a text string",
                  "non-string text");
            check(errorOf(() => user.candidate({ text: "x" })) ===
                      "candidate() requires a customCode string",
                  "missing customCode");
            check(errorOf(() => user.candidate({ text: "x", customCode: "" })) ===
                      "candidate() requires a non-empty customCode string",
                  "empty customCode");
            check(errorOf(() => user.candidate(
                      { text: "x", customCode: "x", comment: 1 })) ===
                      "comment must be a string",
                  "non-string comment");
            check(errorOf(() => user.candidate(
                      { text: "x", customCode: "x", preedit: 1 })) ===
                      "preedit must be a string",
                  "non-string preedit");
            check(errorOf(() => user.candidate(
                      { text: "x", customCode: "x", type: 1 })) ===
                      "type must be a string",
                  "non-string type");
            check(errorOf(() => user.candidate(
                      { text: "x", customCode: "x", quality: "1" })) ===
                      "quality must be a number",
                  "non-number quality");
            check(errorOf(() => user.candidate(
                      { text: "x", customCode: "x", start: -1 })) ===
                      "start must be an integer within the input",
                  "negative start");
            check(errorOf(() => user.candidate(
                      { text: "x", customCode: "x", start: 1.5 })) ===
                      "start must be an integer within the input",
                  "fractional start");
            check(errorOf(() => user.candidate(
                      { text: "x", customCode: "x",
                        start: 18446744073709551616 })) ===
                      "start must be an integer within the input",
                  "oversized start");
            check(errorOf(() => user.candidate(
                      { text: "x", customCode: "x", start: "1" })) ===
                      "start must be a number",
                  "string start");
            check(errorOf(() => user.candidate(
                      { text: "x", customCode: "x", start: 2, end: 1 })) ===
                      "candidate end must not come before its start",
                  "backwards range");

            const valid = user.candidate({
                text: "x", customCode: "x",
                comment: "c", preedit: "p", type: "t",
                quality: 0.5, start: 0, end: 1,
            });
            check(Object.isFrozen(valid), "output is frozen");
            check(Object.keys(valid).length === 0, "no enumerable fields");
            check(JSON.stringify(valid) === "{}", "no data fields");
            return {
                *translate() {
                    yield { text: "validated" };
                },
            };
        })");

    JsTranslator translator(TicketFor("candidate_validation_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "validated");
}

TEST_F(GearTest, UserDictionaryCandidateBecomesNativePhrase) {
    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetBool("phrase_probe/enable_user_dict", true));
    ASSERT_TRUE(config->SetString("phrase_probe/dictionary", "phrase_probe"));
    ASSERT_TRUE(config->SetString("phrase_probe/user_dict", "phrase_probe"));

    WriteModule("phrase_candidate", R"(
        import { userDictionary } from "rime";
        export function create({ engine }) {
            const user = userDictionary(engine, { namespace: "phrase_probe" });
            return {
                *translate() {
                    yield user.candidate({
                        text: "你好",
                        customCode: "ni hao ",
                        preedit: "hon",
                        comment: "hello",
                        type: "english",
                        quality: 0.75,
                        start: 0,
                        end: 1,
                    });
                },
            };
        })");

    Context* context = engine_->context();
    context->set_input("你x");
    Segment segment(0, 4);
    JsTranslator translator(TicketFor("phrase_candidate"), host_);
    an<Translation> translation = translator.Query("你x", segment);
    ASSERT_TRUE(translation) << "module failed to load or threw";
    ASSERT_TRUE(translation->Peek());

    const an<Candidate> candidate = translation->Peek();
    EXPECT_EQ(candidate->text(), "你好");
    EXPECT_EQ(candidate->comment(), "hello");
    EXPECT_EQ(candidate->preedit(), "hon");
    EXPECT_EQ(candidate->type(), "english");
    EXPECT_DOUBLE_EQ(candidate->quality(), 0.75);
    EXPECT_EQ(candidate->start(), 0u);
    EXPECT_EQ(candidate->end(), 3u);

    const an<Candidate> genuine = Candidate::GetGenuineCandidate(candidate);
    const an<Phrase> phrase = As<Phrase>(genuine);
    ASSERT_TRUE(phrase);
    EXPECT_EQ(phrase->entry().text, "你好");
    EXPECT_EQ(phrase->entry().custom_code, "ni hao ");
    EXPECT_EQ(phrase->entry().preedit, "hon");
    EXPECT_EQ(phrase->entry().comment, "hello");
    ASSERT_TRUE(phrase->language());
    EXPECT_EQ(phrase->language()->name(), "phrase_probe");
}

TEST_F(GearTest, UserDictionaryCandidateRangeIsCheckedAtYield) {
    WriteModule("candidate_range_probe", R"(
        import { userDictionary } from "rime";
        export function create() {
            const user = userDictionary("candidate_range_probe");
            return {
                *translate() {
                    yield user.candidate({
                        text: "x",
                        customCode: "x",
                        start: 2,
                    });
                },
            };
        })");

    JsTranslator translator(TicketFor("candidate_range_probe"), host_);
    Context* context = engine_->context();
    context->set_input("x");
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    EXPECT_TRUE(!translation || !translation->Peek());
    EXPECT_TRUE(LogHas("start must be an integer within the input"));
}

TEST_F(GearTest, UserDictionaryCandidateRangeRejectsSplitSurrogateAtYield) {
    WriteModule("candidate_surrogate_probe", R"(
        import { userDictionary } from "rime";
        export function create() {
            const user = userDictionary("candidate_surrogate_probe");
            return {
                *translate() {
                    yield user.candidate({
                        text: "x",
                        customCode: "x",
                        start: 1,
                    });
                },
            };
        })");

    JsTranslator translator(TicketFor("candidate_surrogate_probe"), host_);
    Context* context = engine_->context();
    context->set_input(
        "\xf0\x9f\x98\x80"
        "a");
    an<Translation> translation = translator.Query("x", Segment(0, 5));
    EXPECT_TRUE(!translation || !translation->Peek());
    EXPECT_TRUE(LogHas("start must be on a character boundary in the input"));
}

TEST_F(GearTest, UserDictionaryCandidateIsLearnedAndForgottenByNativeMemory) {
    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetBool("english/enable_user_dict", true));
    ASSERT_TRUE(config->SetString("english/dictionary", ""));
    ASSERT_TRUE(config->SetString("english/user_dict", "learn_probe_user"));
    ASSERT_TRUE(config->SetBool("english/enable_completion", false));
    ASSERT_TRUE(config->SetBool("english/enable_sentence", false));

    WriteModule("learnable_translator", R"(
        import { userDictionary } from "rime";
        export function create({ engine }) {
            const table = engine.translator("table_translator",
                                            { namespace: "english" });
            const user = userDictionary(engine, { namespace: "english" });
            return {
                table,
                *translate(input, segment) {
                    if (input === "flush") {
                        table.query("flush", segment, 1);
                        const found = user.lookup("learnword");
                        yield {
                            text: `${found.length}:` +
                                  `${found[0] ? found[0].text : ""}`,
                        };
                        return;
                    }
                    yield user.candidate({
                        text: "LearnWord",
                        customCode: "learnword ",
                        preedit: "LearnWord",
                        comment: "new",
                        type: "english",
                    });
                },
            };
        })");
    WriteModule("learnable_filter", R"(
        export function create() {
            return {
                *filter(translation) {
                    for (const candidate of translation) {
                        yield candidate.with({
                            text: `${candidate.text}!`,
                            comment: "edited",
                        });
                    }
                },
            };
        })");

    JsTranslator translator(TicketFor("learnable_translator"), host_);
    JsFilter filter(TicketFor("learnable_filter"), host_);
    Context* context = engine_->context();
    context->set_input("LearnWord");

    Segment segment(0, 9);
    segment.tags.insert("abc");
    CandidateList candidates;
    an<Translation> filtered =
        filter.Apply(translator.Query("LearnWord", segment), &candidates);
    ASSERT_TRUE(filtered);
    ASSERT_TRUE(filtered->Peek());
    EXPECT_EQ(filtered->Peek()->text(), "LearnWord!");
    segment.status = Segment::kConfirmed;
    segment.menu = New<Menu>();
    segment.menu->AddTranslation(filtered);
    segment.menu->Prepare(1);

    std::string committed;
    engine_->sink().connect(
        [&committed](const string& text) { committed = text; });
    ASSERT_TRUE(context->composition().AddSegment(segment));
    ASSERT_TRUE(context->Commit());
    EXPECT_EQ(committed, "LearnWord!");

    Segment flush_segment(0, 5);
    flush_segment.tags.insert("abc");
    an<Translation> flush = translator.Query("flush", flush_segment);
    ASSERT_TRUE(flush);
    ASSERT_TRUE(flush->Peek());
    EXPECT_EQ(flush->Peek()->text(), "1:LearnWord");

    context->set_input("LearnWord");
    Segment second(0, 9);
    second.status = Segment::kSelected;
    CandidateList second_candidates;
    an<Translation> second_filtered =
        filter.Apply(translator.Query("LearnWord", second), &second_candidates);
    ASSERT_TRUE(second_filtered);
    ASSERT_TRUE(second_filtered->Peek());
    second.menu = New<Menu>();
    second.menu->AddTranslation(second_filtered);
    second.menu->Prepare(1);
    ASSERT_TRUE(context->composition().AddSegment(second));
    ASSERT_TRUE(context->DeleteCandidate(0));

    an<Translation> forgotten = translator.Query("flush", flush_segment);
    ASSERT_TRUE(forgotten);
    ASSERT_TRUE(forgotten->Peek());
    EXPECT_EQ(forgotten->Peek()->text(), "0:");
}

TEST_F(GearTest, UserDictionaryCandidateLearnsThroughScriptTranslator) {
    const Deployer& deployer = Service::instance().deployer();
    const Syllabary syllabary{"hao", "ni"};
    WritePrism(deployer.staging_dir, "script_learn_dict", syllabary);
    WriteTable(deployer.staging_dir, "script_learn_dict", syllabary, "ni",
               "你");

    Config* config = engine_->schema()->config();
    ASSERT_TRUE(config->SetString("english/dictionary", "script_learn_dict"));
    ASSERT_TRUE(config->SetString("english/prism", "script_learn_dict"));
    ASSERT_TRUE(config->SetString("english/user_dict", "script_learn_user"));
    ASSERT_TRUE(config->SetBool("english/enable_user_dict", true));

    WriteModule("script_learnable_translator", R"(
        import { userDictionary } from "rime";
        export function create({ engine }) {
            const script = engine.translator("script_translator",
                                             { namespace: "english" });
            const user = userDictionary(engine, { namespace: "english" });
            return {
                script,
                *translate(input, segment) {
                    if (input === "flush") {
                        script.query("flush", segment, 1);
                        const found = user.lookup("ni hao");
                        yield {
                            text: `${found.length}:` +
                                  `${found[0] ? found[0].text : ""}`,
                        };
                        return;
                    }
                    yield user.candidate({
                        text: "LearnWord",
                        customCode: "ni hao ",
                        preedit: "LearnWord",
                        type: "english",
                    });
                },
            };
        })");

    JsTranslator translator(TicketFor("script_learnable_translator"), host_);
    Context* context = engine_->context();
    context->set_input("LearnWord");
    Segment segment(0, 9);
    segment.tags.insert("abc");
    an<Translation> translation = translator.Query("LearnWord", segment);
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    segment.status = Segment::kConfirmed;
    segment.menu = New<Menu>();
    segment.menu->AddTranslation(translation);
    segment.menu->Prepare(1);

    std::string committed;
    engine_->sink().connect(
        [&committed](const string& text) { committed = text; });
    ASSERT_TRUE(context->composition().AddSegment(segment));
    ASSERT_TRUE(context->Commit());
    EXPECT_EQ(committed, "LearnWord");

    Segment flush_segment(0, 5);
    flush_segment.tags.insert("abc");
    an<Translation> flush = translator.Query("flush", flush_segment);
    ASSERT_TRUE(flush);
    ASSERT_TRUE(flush->Peek());
    EXPECT_EQ(flush->Peek()->text(), "1:LearnWord");

    context->set_input("LearnWord");
    Segment second(0, 9);
    second.status = Segment::kSelected;
    an<Translation> second_translation = translator.Query("LearnWord", second);
    ASSERT_TRUE(second_translation);
    ASSERT_TRUE(second_translation->Peek());
    second.menu = New<Menu>();
    second.menu->AddTranslation(second_translation);
    second.menu->Prepare(1);
    ASSERT_TRUE(context->composition().AddSegment(second));
    ASSERT_TRUE(context->DeleteCandidate(0));

    an<Translation> forgotten = translator.Query("flush", flush_segment);
    ASSERT_TRUE(forgotten);
    ASSERT_TRUE(forgotten->Peek());
    EXPECT_EQ(forgotten->Peek()->text(), "0:");
}

TEST_F(GearTest, ContextReportsCompositionState) {
    WriteModule("state_translator", R"(
        export function create({ engine }) {
            const context = engine.context;
            return {
                *translate() {
                    const preedit = context.getPreedit();
                    yield {
                        text: `${context.isComposing()}:${preedit.text}:${preedit.caretPos}`,
                    };
                },
            };
        })");

    JsTranslator translator(TicketFor("state_translator"), host_);
    engine_->context()->PushInput("ab");
    an<Translation> translation = translator.Query("x", Segment(0, 2));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    // Composing with two characters puts the caret at the end.
    EXPECT_EQ(translation->Peek()->text(), "true:ab:2");

    engine_->context()->Clear();
    engine_->context()->PushInput("中文");
    translation = translator.Query("x", Segment(0, 2));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "true:中文:2");
}

TEST_F(GearTest, EveryContextMemberHasTheDocumentedType) {
    // One case per member: a binding that disappears or starts returning
    // something else fails here instead of in a user's schema.
    WriteModule("contract_translator", R"(
        export function create({ engine }) {
            const context = engine.context;
            const schema = engine.schema;
            const config = schema.config;
            return {
                *translate() {
                    const failures = [];

                    // [name, call, accepted typeof results]
                    const cases = [
                        // Schema properties are read when the wrapper is made.
                        ["schema.schemaId", () => schema.schemaId, "string"],
                        ["schema.schemaName", () => schema.schemaName, "string"],
                        ["schema.pageSize", () => schema.pageSize, "number"],
                        ["schema.pageDownCycle", () => schema.pageDownCycle, "boolean"],
                        ["schema.selectKeys", () => schema.selectKeys, "string"],
                        ["schema.config", () => schema.config, "object"],

                        // Config answers undefined for an absent path.
                        ["config.get", () => config.get("smoke/missing"), "undefined"],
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
                        ["context.input", () => context.input, "string"],
                        ["context.composition", () => context.composition, "object"],
                        ["context.caretPos", () => context.caretPos, "number"],
                        ["context.confirmedPos", () => context.confirmedPos, "number"],
                        ["context.segments", () => context.segments, "object"],
                        ["context.segment", () => context.segment, "object"],
                        ["context.commitHistory", () => context.commitHistory, "object"],
                        ["context.options", () => context.options, "object"],
                        ["context.properties", () => context.properties, "object"],
                        ["context.commit", () => context.commit(), "boolean"],
                        ["context.getCommitText", () => context.getCommitText(), "string"],
                        ["context.getScriptText", () => context.getScriptText(), "string"],
                        ["context.getPreedit", () => context.getPreedit(), "object"],
                        ["context.getCandidatePreview", () => context.getCandidatePreview(), "object"],
                        ["context.isComposing", () => context.isComposing(), "boolean"],
                        ["context.hasMenu", () => context.hasMenu(), "boolean"],
                        ["context.composition.hasFinishedComposition", () => context.composition.hasFinishedComposition(), "boolean"],
                        ["context.getSelectedCandidate", () => context.getSelectedCandidate(), "object"],
                        ["context.getOption", () => context.getOption("smoke_option"), "boolean"],
                        ["context.getProperty", () => context.getProperty("smoke_prop"), "string"],

                        // Mutations, after the reads.
                        ["context.pushInput", () => context.pushInput("ab"), "boolean"],
                        ["context.popInput", () => context.popInput(), "boolean"],
                        ["context.deleteInput", () => context.deleteInput(), "boolean"],
                        ["context.select", () => context.select(0), "boolean"],
                        ["context.highlight", () => context.highlight(0), "boolean"],
                        ["context.deleteCandidate", () => context.deleteCandidate(0), "boolean"],
                        ["context.confirmCurrentSelection", () => context.confirmCurrentSelection(), "boolean"],
                        ["context.deleteCurrentSelection", () => context.deleteCurrentSelection(), "boolean"],
                        ["context.beginEditing", () => context.beginEditing(), "undefined"],
                        ["context.clearTransientOptions", () => context.clearTransientOptions(), "undefined"],
                        ["context.setOption", () => context.setOption("smoke_option", true), "undefined"],
                        ["context.setProperty", () => context.setProperty("smoke_prop", "v"), "undefined"],
                        ["context.clear", () => context.clear(), "undefined"],

                        ["config.set", () => config.set("smoke/nested", { a: [1, "two"] }), "boolean"],
                        ["config.setBool", () => config.setBool("smoke/a", true), "boolean"],
                        ["config.setInt", () => config.setInt("smoke/b", 1), "boolean"],
                        ["config.setDouble", () => config.setDouble("smoke/c", 1.5), "boolean"],
                        ["config.setString", () => config.setString("smoke/d", "x"), "boolean"],
                        ["engine.context", () => engine.context, "object"],
                        ["engine.schema", () => engine.schema, "object"],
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

                    // The setters must store the value they were given, not
                    // merely report success.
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
                    // A nested map comes back as an object, recursively.
                    const nested = config.get("smoke/nested");
                    if (!nested || nested.a?.[0] !== 1 ||
                        nested.a?.[1] !== "two") {
                        failures.push("config.set stored a nested value it cannot read back");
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

TEST_F(GearTest, ProcessorOnlyMembersAreGated) {
    WriteModule("gated_translator", R"(
        export function create({ engine }) {
            const context = engine.context;
            return {
                *translate() {
                    const messages = [];
                    for (const call of [
                        () => context.reopenPreviousSelection(),
                        () => context.refreshNonConfirmedComposition(),
                        () => context.clearNonConfirmedComposition(),
                    ]) {
                        try {
                            call();
                            messages.push("not gated");
                        } catch (error) {
                            messages.push(error.message);
                        }
                    }
                    yield { text: messages.join("|") };
                },
            };
        })");

    JsTranslator translator(TicketFor("gated_translator"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation);
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(
        translation->Peek()->text(),
        "reopenPreviousSelection is only available to a processor|"
        "refreshNonConfirmedComposition is only available to a processor or "
        "an after option/property callback|"
        "clearNonConfirmedComposition is only available to a processor or an "
        "after option/property callback");
}

TEST_F(GearTest, ProcessorReachesEveryGatedMember) {
    WriteModule("gated_processor", R"(
        export function create({ engine }) {
            const context = engine.context;
            return {
                process() {
                    const failures = [];
                    const cases = [
                        ["setCaretPos", () => context.setCaretPos(1)],
                        ["setInput", () => context.setInput("ab")],
                        ["clearPreviousSegment", () => context.clearPreviousSegment()],
                        ["reopenPreviousSegment", () => context.reopenPreviousSegment(), "boolean"],
                        ["reopenPreviousSelection", () => context.reopenPreviousSelection(), "boolean"],
                        ["abortComposition", () => context.abortComposition()],
                        ["refreshNonConfirmedComposition",
                         () => context.refreshNonConfirmedComposition()],
                        ["clearNonConfirmedComposition",
                         () => context.clearNonConfirmedComposition()],
                    ];
                    for (const [name, call, expected] of cases) {
                        try {
                            const result = call();
                            if (expected && typeof result !== expected) {
                                failures.push(`${name}: returned ${typeof result}, expected ${expected}`);
                            }
                        } catch (error) {
                            failures.push(`${name}: ${error.message}`);
                        }
                    }
                    context.setProperty("gated", failures.length
                        ? failures.join("; ")
                        : "ok");
                    return "accepted";
                },
            };
        })");

    JsProcessor processor(TicketFor("gated_processor"), host_);
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("a")), kAccepted);
    EXPECT_EQ(engine_->context()->get_property("gated"), "ok");
}

TEST_F(GearTest, NativeProcessorRunsWithTheSchemasSelectKeys) {
    // The proxied processor reads select keys when it runs, so assigning them
    // just before the call is enough.
    WriteModule("native_processor_user", R"(
        import { parseKey } from "rime";

        export function create({ engine }) {
            return {
                process() {
                    const selector = engine.processor("selector");
                    engine.schema.selectKeys = "12";
                    const result = selector.process(parseKey("2"));
                    engine.context.setProperty("native.result", result);
                    engine.context.setProperty("native.keys", engine.schema.selectKeys);
                    return "noop";
                },
            };
        })");

    Context* context = engine_->context();
    context->Clear();
    context->set_input("a");
    Segment segment(0, 1);
    segment.status = Segment::kGuess;
    ASSERT_TRUE(context->composition().AddSegment(segment));
    Segment& live = context->composition().back();
    live.menu = New<Menu>();
    auto source = New<FifoTranslation>();
    source->Append(New<SimpleCandidate>("table", 0, 1, "A"));
    source->Append(New<SimpleCandidate>("table", 0, 1, "B"));
    live.menu->AddTranslation(source);
    live.menu->Prepare(2);

    JsProcessor processor(TicketFor("native_processor_user"), host_);
    EXPECT_EQ(processor.ProcessKeyEvent(KeyEvent("x")), kNoop);
    EXPECT_EQ(context->get_property("native.result"), "accepted");
    EXPECT_EQ(context->get_property("native.keys"), "12");
    ASSERT_FALSE(context->composition().empty());
    EXPECT_EQ(context->composition().front().selected_index, 1u);
}

TEST_F(GearTest, EventCallbackCanRefreshComposition) {
    WriteModule("refreshing_observer", R"(
        export function create({ engine }) {
            const context = engine.context;
            context.on("optionUpdate", () => {
                context.refreshNonConfirmedComposition();
                context.setProperty("refreshed", "yes");
            });
            return {};
        })");

    JsProcessor processor(TicketFor("refreshing_observer"), host_);
    engine_->context()->set_option("some_option", true);
    EXPECT_EQ(engine_->context()->get_property("refreshed"), "yes");
}

TEST_F(GearTest, UpdateCallbackCannotRefreshComposition) {
    WriteModule("updating_observer", R"(
        export function create({ engine }) {
            const context = engine.context;
            context.on("update", () => {
                try {
                    context.refreshNonConfirmedComposition();
                } catch (error) {
                    context.setProperty("update_error", error.message);
                }
            });
            return {};
        })");

    JsProcessor processor(TicketFor("updating_observer"), host_);
    engine_->context()->set_input("x");
    EXPECT_EQ(engine_->context()->get_property("update_error"),
              "refreshNonConfirmedComposition is only available to a processor "
              "or an after option/property callback");
}

TEST_F(GearTest, BeforeOptionCallbackCannotRefreshComposition) {
    WriteModule("before_refreshing_observer", R"(
        export function create({ engine }) {
            const context = engine.context;
            context.on("optionUpdate", () => {
                try {
                    context.refreshNonConfirmedComposition();
                    context.setProperty("refresh", "accepted");
                } catch (error) {
                    context.setProperty("refresh", error.message);
                }
                try {
                    context.clearNonConfirmedComposition();
                    context.setProperty("clear", "accepted");
                } catch (error) {
                    context.setProperty("clear", error.message);
                }
            }, { order: "before" });
            return {};
        })");

    JsProcessor processor(TicketFor("before_refreshing_observer"), host_);
    engine_->context()->set_option("some_option", true);
    EXPECT_EQ(engine_->context()->get_property("refresh"),
              "refreshNonConfirmedComposition is only available to a processor "
              "or an after option/property callback");
    EXPECT_EQ(engine_->context()->get_property("clear"),
              "clearNonConfirmedComposition is only available to a processor "
              "or an after option/property callback");
}

TEST_F(GearTest, SubscriptionsCanRunBeforeAndAfterRime) {
    WriteModule("ordered_observer", R"(
        export function create({ engine }) {
            const context = engine.context;
            const trace = [];
            const record = (label) => {
                const segments = context.segments;
                trace.push(
                    `${label}:${segments.length}/${segments[0].status}/` +
                    `${context.segment.status}`);
                context.setProperty("trace", trace.join(","));
            };
            context.on("select", () => record("after1"));
            context.on("select", () => record("before1"), { order: "before" });
            context.on("select", () => record("after2"), { order: "after" });
            context.on("select", () => record("before2"), { order: "before" });
            return {};
        })");

    Context* context = engine_->context();
    context->set_input("ab");
    context->composition().clear();
    ASSERT_TRUE(context->composition().AddSegment(
        MakeSelectableSegment(0, 2, "ab", "甲")));

    JsProcessor observer(TicketFor("ordered_observer"), host_);
    ASSERT_TRUE(context->Select(0));
    EXPECT_EQ(context->get_property("trace"),
              "before1:1/selected/selected,before2:1/selected/selected,"
              "after1:2/confirmed/void,after2:2/confirmed/void");
}

TEST_F(GearTest, SelectAfterCallbackCanRewriteInput) {
    WriteModule("select_rewriter", R"(
        export function create({ engine }) {
            const context = engine.context;
            let stripped = null;
            context.on("select", () => {
                const segment = context.composition.back;
                context.setProperty(
                    "pre", `${segment.status}/${context.input}`);
                stripped = context.input.slice(0, -1);
            }, { order: "before" });
            context.on("select", () => {
                context.setInput(stripped);
                context.setProperty(
                    "post",
                    `${context.input}/` +
                    `${context.composition.hasFinishedComposition()}`);
                if (context.composition.hasFinishedComposition()) {
                    context.commit();
                }
                stripped = null;
            });
            return {};
        })");

    Context* context = engine_->context();
    context->set_input("ab");
    Segmentation& composition = context->composition();
    composition.clear();

    Segment prefix = MakeSelectableSegment(0, 1, "a", "甲");
    prefix.status = Segment::kConfirmed;
    composition.push_back(prefix);
    composition.push_back(MakeSelectableSegment(1, 2, "b", "乙"));

    std::string committed;
    engine_->sink().connect(
        [&committed](const string& text) { committed = text; });

    JsProcessor rewriter(TicketFor("select_rewriter"), host_);
    ASSERT_TRUE(context->Select(0));
    EXPECT_EQ(context->get_property("pre"), "selected/ab");
    EXPECT_EQ(context->get_property("post"), "a/true");
    EXPECT_EQ(committed, "甲");
}

TEST_F(GearTest, OnlyProcessorsAndSelectAfterCanSetInput) {
    WriteModule("input_permissions", R"(
        export function create({ engine }) {
            const context = engine.context;
            const attempts = [];
            const attempt = (name, value) => {
                try {
                    context.setInput(value);
                    attempts.push(`${name}:set:${context.input}`);
                } catch (error) {
                    attempts.push(`${name}:${error.message}`);
                }
                context.setProperty("attempts", attempts.join("|"));
            };
            context.on("select", () => attempt("before", "before"),
                       { order: "before" });
            context.on("select", () => attempt("after", "a"));
            context.on("update", () => attempt("update", "update"));
            return {};
        })");

    Context* context = engine_->context();
    context->set_input("ab");
    context->composition().clear();
    ASSERT_TRUE(context->composition().AddSegment(
        MakeSelectableSegment(0, 2, "ab", "甲")));

    JsProcessor processor(TicketFor("input_permissions"), host_);
    ASSERT_TRUE(context->Select(0));
    EXPECT_EQ(
        context->get_property("attempts"),
        "before:setInput is only available to a processor or an after-select "
        "callback|"
        "update:setInput is only available to a processor or an after-select "
        "callback|"
        "after:set:a");
}

TEST_F(GearTest, SubscriptionOptionsAreValidated) {
    WriteModule("subscription_options", R"(
        export function create({ engine }) {
            const context = engine.context;
            const checks = [];
            const probe = (label, options) => {
                try {
                    context.on("select", () => {}, options);
                    checks.push(`${label}:accepted`);
                } catch (error) {
                    const kind = error instanceof TypeError ? "type" : error.name;
                    checks.push(`${label}:${kind}:${error.message}`);
                }
            };
            probe("string", "before");
            probe("number", 1);
            probe("unknown", { order: "during" });
            probe("wrong-type", { order: 1 });
            probe("omitted", undefined);
            probe("object", {});
            probe("null", null);
            context.setProperty("checks", checks.join("|"));
            return {};
        })");

    JsProcessor processor(TicketFor("subscription_options"), host_);
    EXPECT_EQ(engine_->context()->get_property("checks"),
              "string:type:on() options must be an object|"
              "number:type:on() options must be an object|"
              "unknown:type:on() order must be 'before' or 'after'|"
              "wrong-type:type:on() order must be 'before' or 'after'|"
              "omitted:accepted|object:accepted|null:accepted");
}

TEST_F(GearTest, EveryEventNameCanBeSubscribed) {
    WriteModule("event_probe", R"(
        const events = ["commit", "update", "select", "delete", "abort",
                        "optionUpdate", "propertyUpdate", "unhandledKey"];

        export function create({ engine }) {
            const subscriptions = events.map((event) =>
                engine.context.on(event, () => {}));
            if (subscriptions.some((one) => typeof one.off !== "function")) {
                throw new Error("on() did not return a subscription");
            }
            let refused = false;
            try { engine.context.on("commitment", () => {}); } catch { refused = true; }
            if (!refused) throw new Error("an unknown event was accepted");
            for (const one of subscriptions) one.off();
            return { *translate() { yield { text: "events ok" }; } };
        })");

    JsTranslator translator(TicketFor("event_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "an event name in the doc is not accepted";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "events ok");
}

TEST_F(GearTest, UndocumentedNamesAreUnreachable) {
    // The surface grows by decision, never by accident: a name that shows up
    // here without its line in doc/js-api.md fails this test.
    WriteModule("surface_probe", R"(
        import * as rime from "rime";

        const absent = {
            config: ["save", "load", "saveToFile", "loadFromFile", "getItem",
                     "setItem", "getValue", "setValue", "getList", "getMap",
                     "setList", "setMap"],
            engine: ["activeEngine", "compose", "create"],
            context: ["setComposition", "segmentation", "menu",
                      "memory", "dictionary", "userDictionary", "connection",
                      "getConfirmedPosition", "getCandidate",
                      "hasFinishedComposition", "confirmPreviousSelection",
                      "commitNotifier",
                      "selectNotifier", "updateNotifier", "deleteNotifier",
                      "abortNotifier", "optionUpdateNotifier",
                      "propertyUpdateNotifier", "unhandledKeyNotifier"],
        };

        const exported = [
            "Candidate", "Composition", "Config", "ConfigFile", "Context",
            "Engine", "Schema", "Segment", "Dictionary", "Opencc", "Projection",
            "Reverse", "Store", "ComponentData", "Processor", "Translator",
            "Subscription", "UserDictionary", "KeyModifier", "apiVersion",
            "componentData", "configFile", "dictionary", "distribution",
            "getInstallationId", "opencc", "parseKey", "parseSequence",
            "projection", "reverse", "reverseFile", "schema", "sharedDataDir",
            "store", "syncDir", "userDataDir", "userDictionary", "userId",
            "version",
        ];

        function complain(where, names) {
            const found = names.filter((name) => name in where);
            if (found.length) throw new Error(`${found.join(", ")} is not in the contract`);
        }

        export function create({ engine }) {
            complain(engine.schema.config, absent.config);
            complain(engine, absent.engine);
            complain(engine.context, absent.context);
            const extra = Object.keys(rime).filter((name) => !exported.includes(name));
            const missing = exported.filter((name) => !(name in rime));
            if (extra.length || missing.length) {
                throw new Error(`exports differ: extra ${extra}, missing ${missing}`);
            }
            return {
                *translate() { yield { text: "surface ok" }; },
            };
        })");

    JsTranslator translator(TicketFor("surface_probe"), host_);
    an<Translation> translation = translator.Query("x", Segment(0, 1));
    ASSERT_TRUE(translation) << "the surface changed without its doc line";
    ASSERT_TRUE(translation->Peek());
    EXPECT_EQ(translation->Peek()->text(), "surface ok");
}

}  // namespace
}  // namespace test
}  // namespace js
}  // namespace rime
