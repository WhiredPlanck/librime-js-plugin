import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";

import { store, userDataDir } from "rime";
import { createHost } from "./harness.js";

import * as calculator from "../../sample/js/calculator_translator.js";
import * as coldWordDrop from "../../sample/js/cold_word_drop.js";
import * as dateSegmentor from "../../sample/js/date_segmentor.js";
import * as dateTranslator from "../../sample/js/date_translator.js";
import * as forceUpperAux from "../../sample/js/force_upper_aux.js";
import * as inputStats from "../../sample/js/input_stats.js";
import * as numpadSelect from "../../sample/js/numpad_select.js";
import * as partialCommit from "../../sample/js/partial_commit.js";
import * as shardedPins from "../../sample/js/sharded_pins.js";
import * as sortByPinyin from "../../sample/js/sort_by_pinyin.js";
import * as userPin from "../../sample/js/user_pin.js";

test("date_translator answers its own input", () => {
    const host = createHost();
    const translator = host.translator(dateTranslator, { name: "date_translator" });
    const candidates = translator.query("date");
    assert.equal(candidates.length, 2);
    assert.match(candidates[0].text, /^\d{4}-\d{2}-\d{2}$/);
    assert.deepEqual(translator.query("datex"), []);
});

test("calculator_translator only answers a calculator segment", () => {
    const host = createHost();
    const translator = host.translator(calculator, { name: "calculator_translator" });
    const segment = host.addSegment({ start: 0, end: 4, tags: ["calculator"], candidates: [] });
    const candidates = translator.query("=1+2", segment);
    assert.equal(candidates[0].text, "3");
    assert.equal(candidates[0].quality, 100000);
    assert.deepEqual(translator.query("=1+2", host.addSegment({ start: 0, end: 4, candidates: [] })), []);
});

test("calculator_translator evaluates JavaScript expressions and reads its settings", () => {
    const host = createHost();
    const translator = host.translator(calculator, { name: "calculator_translator" });
    const segment = host.addSegment({
        start: 0,
        end: 20,
        tags: ["calculator"],
        candidates: [],
    });

    const infinity = translator.query("=1/0", segment);
    assert.deepEqual(infinity.map((candidate) => candidate.text),
        ["Infinity", "1/0=Infinity"]);
    assert.equal(infinity[0].comment, "计算");

    const maximum = translator.query("=Math.max(1, 2, 3)", segment);
    assert.deepEqual(maximum.map((candidate) => candidate.text),
        ["3", "Math.max(1, 2, 3)=3"]);

    const broken = translator.query("=1+", segment);
    assert.equal(broken.length, 1);
    assert.equal(broken[0].text, "1+");
    assert.match(broken[0].comment, /^无法计算：/);
    assert.deepEqual(translator.query("=  ", segment), []);

    const customHost = createHost({
        config: {
            calculator_translator: {
                prefix: "calc:",
                show_prefix: true,
                result_comment: "R",
                equation_comment: "E",
                error_comment: "ERR",
            },
        },
    });
    const custom = customHost.translator(calculator, { name: "calculator_translator" });
    const customSegment = customHost.addSegment({
        start: 0,
        end: 12,
        tags: ["calculator"],
        candidates: [],
    });
    const customResult = custom.query("calc:2**3", customSegment);
    assert.deepEqual(customResult.map((candidate) => candidate.text),
        ["8", "2**3=8"]);
    assert.equal(customResult[0].comment, "R");
    assert.equal(customResult[0].preedit, "2**3");
    assert.equal(customResult[1].comment, "E");
    assert.equal(customResult[1].preedit, "2**3");
    const customError = custom.query("calc:1+", customSegment);
    assert.equal(customError[0].text, "1+");
    assert.match(customError[0].comment, /^ERR：/);
    assert.deepEqual(custom.query("calc:   ", customSegment), []);
});

test("cold_word_drop marks the selected word for its filter", () => {
    const values = store("cold_word_drop");
    values.clear();

    const host = createHost();
    host.compose({ input: "a", segments: [{ start: 0, end: 1, candidates: [{ text: "我" }] }] });
    const processor = host.processor(coldWordDrop, { name: "cold_word_drop" });
    assert.equal(processor.process("Control+d"), "accepted");
    assert.deepEqual(values.get("drop"), ["我"]);

    const filter = host.filter(coldWordDrop, { name: "cold_word_drop" });
    const kept = filter.apply([{ text: "我" }, { text: "你" }]);
    assert.deepEqual(kept.map((candidate) => candidate.text), ["你"]);
});

test("partial_commit cuts the input at the Nth syllable", () => {
    const host = createHost({ config: { partial_commit: { control_digits: true } } });
    host.compose({
        input: "nihaoa",
        segments: [
            { start: 0, end: 2, status: "selected", candidates: [{ text: "你", syllables: [{ start: 0, end: 2 }] }] },
            {
                start: 2,
                end: 6,
                status: "guess",
                candidates: [{ text: "好嘛", syllables: [{ start: 2, end: 4 }, { start: 4, end: 6 }] }],
            },
        ],
    });
    const processor = host.processor(partialCommit, { name: "partial_commit" });

    assert.equal(processor.process("Control+1"), "accepted");
    assert.deepEqual(host.committed, ["你好"]);
    assert.equal(host.context.input, "oa");
});

test("partial_commit clamps the count to the candidate", () => {
    const host = createHost({ config: { partial_commit: { control_digits: true } } });
    host.compose({
        input: "nihaoa",
        segments: [
            { start: 0, end: 2, status: "selected", candidates: [{ text: "你", syllables: [{ start: 0, end: 2 }] }] },
            {
                start: 2,
                end: 6,
                status: "guess",
                candidates: [{ text: "好嘛", syllables: [{ start: 2, end: 4 }, { start: 4, end: 6 }] }],
            },
        ],
    });
    const processor = host.processor(partialCommit, { name: "partial_commit" });

    assert.equal(processor.process("Control+0"), "accepted");
    assert.deepEqual(host.committed, ["你好嘛"]);
    assert.equal(host.context.input, "");
});

test("partial_commit ignores a plain digit", () => {
    const host = createHost({ config: { partial_commit: { control_digits: true } } });
    host.compose({ input: "ni", segments: [{ start: 0, end: 2, candidates: [{ text: "你" }] }] });
    const processor = host.processor(partialCommit, { name: "partial_commit" });
    assert.equal(processor.process("1"), "noop");
    assert.deepEqual(host.committed, []);
});

test("date_segmentor tags a literal date", () => {
    const host = createHost();
    const segmentor = host.segmentor(dateSegmentor, { name: "date_segmentor" });
    host.compose({ input: "2026-01-31x" });
    assert.deepEqual(segmentor.segment(), { segments: [{ start: 0, end: 10, tags: ["date"] }] });
    host.compose({ input: "hello" });
    assert.equal(segmentor.segment(), undefined);
});

test("force_upper_aux locks the auxiliary codes and cycles the length", () => {
    const host = createHost({
        config: { translator: { dictionary: "force_upper_aux_test" } },
        reverse: { force_upper_aux_test: { "你": "ni", "好": "hao" } },
    });
    host.compose({
        input: "nihc",
        segments: [
            {
                start: 0,
                end: 4,
                candidates: [{ text: "你好", syllables: [{ start: 0, end: 2 }, { start: 2, end: 4 }] }],
            },
        ],
    });
    const processor = host.processor(forceUpperAux, { name: "force_upper_aux" });
    host.update();

    assert.equal(processor.process("Tab"), "accepted");
    assert.equal(host.context.input, "niNIhcHA");
    assert.equal(processor.process("Tab"), "accepted");
    assert.equal(host.context.input, "niNIhc");
    assert.equal(processor.process("Tab"), "accepted");
    assert.equal(host.context.input, "niNIhcHA");
    assert.equal(processor.process("BackSpace"), "accepted");
    assert.equal(host.context.input, "nihc");
});

test("force_upper_aux restores the input on a single syllable", () => {
    const host = createHost({
        config: { translator: { dictionary: "force_upper_aux_test" } },
        reverse: { force_upper_aux_test: { "你": "ni" } },
    });
    host.compose({ input: "ni", segments: [{ start: 0, end: 2, candidates: [{ text: "你" }] }] });
    const processor = host.processor(forceUpperAux, { name: "force_upper_aux" });

    assert.equal(processor.process("Tab"), "accepted");
    assert.equal(host.context.input, "niNI");
    assert.equal(processor.process("Tab"), "accepted");
    assert.equal(host.context.input, "ni");
});

test("force_upper_aux leaves words without an auxiliary code alone", () => {
    const host = createHost({
        config: { translator: { dictionary: "force_upper_aux_test" } },
        reverse: { force_upper_aux_test: { "你": "ni" } },
    });
    host.compose({ input: "ma", segments: [{ start: 0, end: 2, candidates: [{ text: "嘛" }] }] });
    const processor = host.processor(forceUpperAux, { name: "force_upper_aux" });

    assert.equal(processor.process("Tab"), "noop");
    assert.equal(host.context.input, "ma");
});

test("force_upper_aux ignores a special-mode segment", () => {
    const host = createHost({
        config: { translator: { dictionary: "force_upper_aux_test" } },
        reverse: { force_upper_aux_test: { "你": "ni" } },
    });
    host.compose({
        input: "ni",
        segments: [{ start: 0, end: 2, tags: ["calculator"], candidates: [{ text: "你" }] }],
    });
    const processor = host.processor(forceUpperAux, { name: "force_upper_aux" });

    assert.equal(processor.process("Tab"), "noop");
    assert.equal(host.context.input, "ni");
});

test("force_upper_aux starts the shorter lock from the earlier word", () => {
    const host = createHost({
        config: { translator: { dictionary: "force_upper_aux_test" } },
        reverse: { force_upper_aux_test: { "你": "nu", "好": "hao", "泥": "ni" } },
    });
    const processor = host.processor(forceUpperAux, { name: "force_upper_aux" });

    // One syllable first, so the update subscription records 泥 as the word
    // rime offered at that length.
    host.compose({ input: "ni", segments: [{ start: 0, end: 2, candidates: [{ text: "泥" }] }] });
    host.update();

    host.compose({
        input: "nihc",
        segments: [
            {
                start: 0,
                end: 4,
                candidates: [{ text: "你好", syllables: [{ start: 0, end: 2 }, { start: 2, end: 4 }] }],
            },
        ],
    });
    host.update();

    assert.equal(processor.process("Tab"), "accepted");
    assert.equal(host.context.input, "niNUhcHA");
    assert.equal(processor.process("Tab"), "accepted");
    assert.equal(host.context.input, "niNIhc");
});

test("sort_by_pinyin reorders readings and keeps the rest in place", () => {
    const host = createHost();
    host.compose({
        input: "nihao",
        segments: [{ start: 0, end: 5, candidates: [] }],
    });
    const filter = host.filter(sortByPinyin, { name: "sort_by_pinyin" });

    const reordered = filter.apply([
        { text: "你", comment: "［ni］", type: "table" },
        { text: "无读音", type: "table" },
        { text: "你好", comment: "〖nǐ hǎo〗", type: "table" },
        { text: "尼", comment: "［ni］", type: "table" },
        { text: "拟好", comment: "［ni hao］", type: "user_phrase" },
    ]);
    assert.deepEqual(
        reordered.map((candidate) => candidate.text),
        ["你好", "无读音", "你", "尼", "拟好"],
    );

    // A one-letter code says too little to reorder.
    host.compose({
        input: "n",
        segments: [{ start: 0, end: 1, candidates: [] }],
    });
    const short = filter.apply([
        { text: "你", comment: "［ni］" },
        { text: "尼", comment: "［ni］" },
    ]);
    assert.deepEqual(short.map((candidate) => candidate.text), ["你", "尼"]);
});

test("user_pin learns a pin from code//word and shows it first", () => {
    const pins = store("user_pin");
    pins.clear();
    const host = createHost();
    const translator = host.translator(userPin, { name: "user_pin" });

    host.compose({
        input: "nihao//hello",
        segments: [{ start: 0, end: 12, candidates: [{ text: "hello" }] }],
    });
    const tip = translator.query("nihao//hello");
    assert.equal(tip.length, 1);
    assert.equal(tip[0].text, "hello");
    assert.equal(tip[0].comment, "➕📌");
    assert.equal(tip[0].type, "pin_tip");

    host.update();
    assert.equal(host.context.segment.prompt, "〔加词〕 | nihao");
    assert.equal(host.context.commit(), true);
    assert.deepEqual(host.committed, ["hello"]);
    assert.deepEqual(pins.get("pins"), { nihao: ["hello"] });

    const filter = host.filter(userPin, { name: "user_pin" });
    host.compose({
        input: "nihao",
        segments: [{ start: 0, end: 5, candidates: [{ text: "你好" }] }],
    });
    const filtered = filter.apply([{ text: "你好" }, { text: "拟好" }]);
    assert.deepEqual(filtered.map((candidate) => candidate.text),
                     ["hello", "你好", "拟好"]);
    assert.equal(filtered[0].comment, "📌");
    assert.equal(filtered[0].type, "pinned");
    assert.equal(filtered[0].preedit, "nihao");
});

test("user_pin toggles and reorders pins across modules", () => {
    const pins = store("user_pin");
    pins.clear();
    const host = createHost();
    const processor = host.processor(userPin, { name: "user_pin" });
    const filter = host.filter(userPin, { name: "user_pin" });
    host.compose({
        input: "nihao",
        segments: [{
            start: 0,
            end: 5,
            candidates: [{ text: "你好" }, { text: "拟好" }, { text: "泥好" }],
        }],
    });

    assert.equal(processor.process("Control+t"), "accepted");
    assert.deepEqual(pins.get("pins"), { nihao: ["你好"] });

    host.context.highlight(1);
    assert.equal(processor.process("Control+t"), "accepted");
    assert.deepEqual(pins.get("pins"), { nihao: ["拟好", "你好"] });

    const ordered = filter.apply([{ text: "你好" }, { text: "拟好" }, { text: "泥好" }]);
    assert.deepEqual(ordered.map((candidate) => candidate.text),
                     ["拟好", "你好", "泥好"]);

    assert.equal(processor.process("Control+equal"), "accepted");
    assert.deepEqual(pins.get("pins"), { nihao: ["你好", "拟好"] });

    host.context.highlight(2);
    assert.equal(processor.process("Control+minus"), "noop");
    assert.deepEqual(pins.get("pins"), { nihao: ["你好", "拟好"] });

    host.context.highlight(1);
    assert.equal(processor.process("Control+t"), "accepted");
    assert.deepEqual(pins.get("pins"), { nihao: ["你好"] });
});

test("user_pin updates and clears the add-word prompt", () => {
    const host = createHost({
        config: {
            user_pin: {
                prompt: "pin",
                infix: "::",
                indicator: "★",
                max: 1,
            },
        },
    });
    const translator = host.translator(userPin, { name: "user_pin" });
    host.compose({
        input: "nihao::",
        segments: [{ start: 0, end: 7, candidates: [] }],
    });
    host.update();
    assert.equal(host.context.segment.prompt, "pin | nihao");

    host.compose({
        input: "nihao",
        segments: [{ start: 0, end: 5, candidates: [] }],
    });
    host.update();
    assert.equal(host.context.segment.prompt, "");

    host.compose({
        input: "nihao::world",
        segments: [{ start: 0, end: 12, candidates: [{ text: "world" }, { text: "hello" }] }],
    });
    host.context.select(0);
    assert.equal(host.context.segment.prompt, "pin | nihao");
    assert.equal(host.context.commit(), true);
    assert.deepEqual(store("user_pin").get("pins"), { nihao: ["world"] });

    host.compose({
        input: "nihao::again",
        segments: [{ start: 0, end: 12, candidates: [{ text: "again" }] }],
    });
    assert.equal(host.context.commit(), true);
    assert.deepEqual(store("user_pin").get("pins"), { nihao: ["again"] });

    host.compose({
        input: "nihao::world",
        segments: [
            { start: 0, end: 2, status: "selected", candidates: [{ text: "你" }] },
            { start: 2, end: 12, status: "selected", candidates: [{ text: "world" }] },
        ],
    });
    host.update();
    assert.equal(host.context.segment.prompt, "pin | hao");
    assert.equal(host.context.commit(), true);
    assert.deepEqual(store("user_pin").get("pins"),
        { nihao: ["again"], hao: ["world"] });
});

test("sharded_pins writes one schema-scoped shard per code bucket", () => {
    const schemaId = "sample_sharded_pins";
    const root = path.join(userDataDir, "js-data", "schema", schemaId, "sharded_pins");
    fs.rmSync(root, { recursive: true, force: true });
    const host = createHost({
        schemaId,
        config: { sharded_pins: { indicator: "★", max: 2 } },
    });
    const processor = host.processor(shardedPins, { name: "sharded_pins" });
    const filter = host.filter(shardedPins, { name: "sharded_pins" });

    host.compose({
        input: "nihao",
        segments: [{ start: 0, end: 5, candidates: [{ text: "你好" }, { text: "拟好" }] }],
    });
    assert.equal(processor.process("Control+t"), "accepted");
    const pinned = filter.apply([{ text: "你好" }, { text: "拟好" }]);
    assert.deepEqual(pinned.map((candidate) => candidate.text), ["你好", "拟好"]);
    assert.equal(pinned[0].comment, "★");
    assert.equal(pinned[0].type, "pinned");

    const shardDir = path.join(root, "shards");
    const shardFiles = () =>
        fs.readdirSync(shardDir).filter((file) => /^\d{2}\.json$/.test(file));
    const rows = () => Object.fromEntries(shardFiles().flatMap((file) =>
        JSON.parse(fs.readFileSync(path.join(shardDir, file), "utf8"))));
    assert.deepEqual(rows(), { nihao: ["你好"] });

    host.compose({
        input: "ma",
        segments: [{ start: 0, end: 2, candidates: [{ text: "妈" }] }],
    });
    assert.equal(processor.process("Control+t"), "accepted");
    assert.deepEqual(rows(), { nihao: ["你好"], ma: ["妈"] });
    assert.equal(shardFiles().length <= 2, true);

    host.compose({
        input: "nihao",
        segments: [{ start: 0, end: 5, candidates: [{ text: "拟好" }, { text: "你好" }] }],
    });
    assert.equal(processor.process("Control+t"), "accepted");
    assert.deepEqual(rows().nihao, ["拟好", "你好"]);

    const fresh = createHost({ schemaId });
    const freshFilter = fresh.filter(shardedPins, { name: "sharded_pins" });
    fresh.compose({
        input: "nihao",
        segments: [{ start: 0, end: 5, candidates: [{ text: "你好" }] }],
    });
    assert.deepEqual(
        freshFilter.apply([{ text: "你好" }]).map((candidate) => candidate.text),
        ["拟好", "你好"],
    );

    const nihaoShard = shardFiles().find((file) =>
        JSON.parse(fs.readFileSync(path.join(shardDir, file), "utf8"))
            .some(([code]) => code === "nihao"));
    fs.writeFileSync(path.join(shardDir, nihaoShard), "{broken");
    const warnings = [];
    const warn = console.warn;
    console.warn = (...args) => warnings.push(args.join(" "));
    try {
        const recoveredHost = createHost({ schemaId });
        const recoveredProcessor = recoveredHost.processor(shardedPins, { name: "sharded_pins" });
        const recoveredFilter = recoveredHost.filter(shardedPins, { name: "sharded_pins" });
        recoveredHost.compose({
            input: "nihao",
            segments: [{ start: 0, end: 5, candidates: [{ text: "你好" }] }],
        });
        assert.deepEqual(
            recoveredFilter.apply([{ text: "你好" }]).map((candidate) => candidate.text),
            ["你好"],
        );
        assert.equal(recoveredProcessor.process("Control+t"), "accepted");
        assert.equal(warnings.length, 1);
        assert.match(warnings[0], /malformed/);
    } finally {
        console.warn = warn;
    }
    assert.deepEqual(rows().nihao, ["你好"]);
});

test("input_stats batches daily shards and sums them across installations", () => {
    const schemaId = "sample_input_stats";
    const root = path.join(userDataDir, "js-data", "user", "input_stats");
    fs.rmSync(root, { recursive: true, force: true });

    const host = createHost({ schemaId });
    host.processor(inputStats, { name: "input_stats" });
    const translator = host.translator(inputStats, { name: "input_stats" });
    const commit = (target, text) => {
        target.compose({
            input: "x",
            segments: [{ start: 0, end: 1, candidates: [{ text }] }],
        });
        assert.equal(target.context.commit(), true);
    };

    commit(host, "你好");
    commit(host, "世界a");

    const day = translator.query("stats")[0];
    assert.equal(day.text, "统计：2 条，5 字");
    assert.match(day.comment, /^\d{8}$/);
    const dayFile = path.join(
        root, "schemas", schemaId, "local", `${day.comment}.json`,
    );
    assert.deepEqual(JSON.parse(fs.readFileSync(dayFile, "utf8")), {
        commits: 2,
        chars: 5,
    });

    const phone = createHost({
        schemaId,
        config: { input_stats: { installation: "phone" } },
    });
    phone.processor(inputStats, { name: "input_stats" });
    commit(phone, "好");
    assert.equal(translator.query("stats")[0].text, "统计：3 条，6 字");
    assert.equal(translator.query(`stats/${day.comment.slice(0, 4)}`)[0].text,
                 "统计：3 条，6 字");
    assert.equal(translator.query("stats/all")[0].text, "统计：3 条，6 字");
    assert.deepEqual(translator.query("stats/1999"), []);
    assert.deepEqual(translator.query("stats/"), []);
    assert.deepEqual(translator.query("stats/latest"), []);

    const fresh = createHost({ schemaId });
    const freshTranslator = fresh.translator(inputStats, { name: "input_stats" });
    assert.equal(freshTranslator.query("stats")[0].text, "统计：3 条，6 字");
    assert.deepEqual(
        fs.readdirSync(path.join(root, "schemas", schemaId)).sort(),
        ["local", "phone"],
    );
});

test("input_stats uses getInstallationId before local fallback", () => {
    const schemaId = "sample_input_stats_installation_id";
    const root = path.join(userDataDir, "js-data", "user", "input_stats");
    const installationFile = path.join(userDataDir, "installation.yaml");
    fs.rmSync(root, { recursive: true, force: true });
    fs.rmSync(installationFile, { force: true });
    try {
        fs.writeFileSync(installationFile, 'installation_id: "laptop"\n');
        const host = createHost({
            schemaId,
            config: { input_stats: { installation: "  " } },
        });
        host.processor(inputStats, { name: "input_stats" });
        const translator = host.translator(inputStats, { name: "input_stats" });
        host.compose({
            input: "x",
            segments: [{ start: 0, end: 1, candidates: [{ text: "你好" }] }],
        });
        assert.equal(host.context.commit(), true);
        const day = translator.query("stats")[0];
        const file = path.join(root, "schemas", schemaId, "laptop", `${day.comment}.json`);
        assert.deepEqual(JSON.parse(fs.readFileSync(file, "utf8")), { commits: 1, chars: 2 });
    } finally {
        fs.rmSync(root, { recursive: true, force: true });
        fs.rmSync(installationFile, { force: true });
    }
});

test("numpad_select maps the keypad onto the current page", () => {
    const host = createHost({ config: { keypad_select: { page_size: 5 } } });
    const segment = host.addSegment({
        start: 0,
        end: 1,
        status: "guess",
        candidates: Array.from({ length: 8 }, (_, i) => ({ text: String(i) })),
    });
    const processor = host.processor(numpadSelect, { name: "numpad_select" });

    assert.equal(processor.process("KP_2"), "accepted");
    assert.equal(segment.selectedIndex, 1);
    assert.equal(processor.process("KP_9"), "noop");
    assert.equal(host.context.select(5), true);
    assert.equal(processor.process("KP_2"), "accepted");
    assert.equal(segment.selectedIndex, 6);
    assert.equal(processor.process("2"), "noop");
});

test("numpad_select clamps the last key to the menu", () => {
    const host = createHost({ config: { keypad_select: { page_size: 10 } } });
    const segment = host.addSegment({
        start: 0,
        end: 1,
        candidates: [{ text: "a" }, { text: "b" }, { text: "c" }],
    });
    const processor = host.processor(numpadSelect, { name: "numpad_select" });

    assert.equal(processor.process("KP_9"), "accepted");
    assert.equal(segment.selectedIndex, 2);
});
