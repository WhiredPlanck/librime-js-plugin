import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";

import {
    Candidate,
    ComponentData,
    ConfigFile,
    KeyModifier,
    Opencc,
    componentData,
    configFile,
    dictionary,
    getInstallationId,
    opencc,
    parseKey,
    reverse,
    schema,
    store,
    userDataDir,
} from "rime";
import { createHost, key } from "./harness.js";

test("a candidate is a view with no own fields", () => {
    const host = createHost();
    const segment = host.addSegment({ start: 0, end: 2, candidates: [{ text: "你好" }] });
    const candidate = segment.selectedCandidate;

    assert.deepEqual(Object.keys(candidate), []);
    assert.deepEqual({ ...candidate }, {});
    assert.equal(candidate.type, "test");
    assert.equal(candidate.source, "test");
    assert.equal(candidate.genuine, candidate);
    assert.equal(candidate.queryRange, null);
    assert.deepEqual(candidate.toJSON(), {
        text: "你好",
        comment: "",
        preedit: "",
        quality: 0,
        type: "test",
        start: 0,
        end: 2,
    });

    const derived = candidate.with({ text: "改", quality: 3 });
    assert.notEqual(derived, candidate);
    assert.equal(derived.text, "改");
    assert.equal(derived.quality, 3);
    assert.equal(derived.type, "test");
    assert.equal(derived.source, "test");
    assert.equal(derived.genuine, candidate);
    assert.equal(derived.start, 0);
    assert.equal(derived.end, 2);

    assert.throws(() => new Candidate(), TypeError);
});

test("a candidate view exposes kind and phrase metadata", () => {
    const host = createHost();
    const candidate = host.addSegment({
        start: 0,
        end: 1,
        candidates: [{
            text: "词",
            kind: "phrase",
            phrase: { language: "luna", weight: -2.5, commitCount: 4 },
        }],
    }).selectedCandidate;
    assert.equal(candidate.kind, "phrase");
    assert.deepEqual(candidate.phrase, { language: "luna", weight: -2.5, commitCount: 4 });
    assert.ok(Object.isFrozen(candidate.phrase));
    assert.equal(candidate.toJSON().kind, undefined);
    assert.equal(candidate.toJSON().phrase, undefined);

    const shadow = candidate.with({ comment: "x" });
    assert.equal(shadow.kind, "shadow");
    assert.equal(shadow.phrase, null);
    assert.equal(shadow.genuine.kind, "phrase");
    assert.equal(shadow.genuine.phrase.language, "luna");
    assert.equal(shadow.genuine.phrase.weight, -2.5);
    assert.equal(shadow.genuine.phrase.commitCount, 4);

    const simple = host.addSegment({ start: 0, end: 1, candidates: [{ text: "x" }] }).selectedCandidate;
    assert.equal(simple.kind, "simple");
    assert.equal(simple.phrase, null);
    const barePhrase = host.addSegment({
        start: 0,
        end: 1,
        candidates: [{ text: "x", kind: "phrase", phrase: { language: null } }],
    }).selectedCandidate;
    assert.deepEqual(barePhrase.phrase, { language: null, weight: 0, commitCount: 0 });

    assert.throws(() => host.addSegment({
        start: 0,
        end: 1,
        candidates: [{ text: "x", kind: "bogus" }],
    }), /unknown candidate kind/);
    assert.throws(() => host.addSegment({
        start: 0,
        end: 1,
        candidates: [{ text: "x", phrase: "bad" }],
    }), /phrase metadata needs an object/);
    assert.throws(() => host.addSegment({
        start: 0,
        end: 1,
        candidates: [{ text: "x", phrase: { language: 1 } }],
    }), /language must be a string or null/);
    assert.throws(() => host.addSegment({
        start: 0,
        end: 1,
        candidates: [{ text: "x", phrase: { weight: "1" } }],
    }), /weight must be a number/);
    assert.throws(() => host.addSegment({
        start: 0,
        end: 1,
        candidates: [{ text: "x", phrase: { commitCount: -1 } }],
    }), /commitCount must be a non-negative integer/);
});

test("a candidate can rewrite its range while keeping its genuine candidate", () => {
    const host = createHost();
    host.compose({
        input: "abcd",
        segments: [{
            start: 0,
            end: 3,
            candidates: [{
                text: "你好吗",
                syllables: [{ start: 0, end: 2 }, { start: 2, end: 3 }],
            }],
        }],
    });
    const candidate = host.context.segments[0].selectedCandidate;
    const rewritten = candidate.with({ end: 4 });
    assert.equal(rewritten.start, 0);
    assert.equal(rewritten.end, 4);
    assert.equal(rewritten.toJSON().end, 4);
    assert.deepEqual(rewritten.syllables, [
        { start: 0, end: 2 },
        { start: 2, end: 3 },
        { start: 3, end: 4 },
    ]);
    assert.equal(rewritten.genuine, candidate);
    assert.equal(candidate.end, 3);
    assert.deepEqual(candidate.syllables, [{ start: 0, end: 2 }, { start: 2, end: 3 }]);

    const partial = candidate.with({ start: 1 });
    assert.equal(partial.start, 1);
    assert.equal(partial.end, 3);
    assert.deepEqual(partial.syllables, [{ start: 1, end: 2 }, { start: 2, end: 3 }]);

    const simple = host.addSegment({
        start: 0,
        end: 3,
        candidates: [{ text: "abc" }],
    }).selectedCandidate;
    assert.deepEqual(simple.syllables, [{ start: 0, end: 3 }]);
    assert.deepEqual(simple.with({ start: 1, end: 4 }).syllables, [{ start: 1, end: 4 }]);
    assert.equal(simple.with({ end: 4 }).genuine, simple);
    assert.deepEqual(simple.with({ start: 1, end: 1 }).syllables, [{ start: 1, end: 1 }]);
    assert.deepEqual(rewritten.with({ start: 1, end: 1 }).syllables, [{ start: 1, end: 1 }]);

    const unknown = host.addSegment({
        start: 0,
        end: 3,
        candidates: [{ text: "abc", syllables: [] }],
    }).selectedCandidate;
    assert.equal(unknown.syllables, null);
    assert.equal(unknown.with({ end: 2 }).syllables, null);
});

test("a candidate keeps its query range provenance across rewrites", () => {
    const host = createHost();
    host.compose({
        input: "abcd",
        segments: [{
            start: 0,
            end: 3,
            candidates: [{ text: "abc", queryRange: { start: 0, end: 5 } }],
        }],
    });
    const candidate = host.context.segments[0].selectedCandidate;
    assert.deepEqual(candidate.queryRange, { start: 0, end: 5 });
    assert.deepEqual(candidate.genuine.queryRange, { start: 0, end: 5 });
    assert.deepEqual(candidate.with({ quality: 2 }).queryRange, { start: 0, end: 5 });
    const rewritten = candidate.with({ start: 1, end: 4 });
    assert.deepEqual(rewritten.queryRange, { start: 0, end: 5 });
    assert.equal(rewritten.toJSON().queryRange, undefined);
    assert.throws(() => host.addSegment({
        start: 0,
        end: 3,
        candidates: [{ text: "abc", queryRange: { start: 2, end: 1 } }],
    }), /integer start and end/);
});

test("candidate with() validates range overrides", () => {
    const host = createHost();
    host.compose({
        input: "abcd",
        segments: [{ start: 0, end: 3, candidates: [{ text: "abc" }] }],
    });
    const candidate = host.context.segments[0].selectedCandidate;
    assert.throws(() => candidate.with({ end: 5 }), /end must be an integer within the input/);
    assert.throws(() => candidate.with({ start: -1 }), /start must be an integer within the input/);
    assert.throws(() => candidate.with({ end: 1.5 }), /end must be an integer within the input/);
    assert.throws(() => candidate.with({ start: "1" }), /start must be a number/);
    assert.throws(() => candidate.with({ start: 2, end: 1 }), /end must not come before its start/);
    assert.throws(() => candidate.with({ source: "x" }), /cannot change 'source'/);

    const emoji_host = createHost();
    emoji_host.compose({
        input: "😀a",
        segments: [{ start: 0, end: 3, candidates: [{ text: "😀" }] }],
    });
    const emoji_candidate = emoji_host.context.segments[0].selectedCandidate;
    assert.throws(() => emoji_candidate.with({ end: 1 }), /character boundary/);
    assert.equal(emoji_candidate.with({ end: 2 }).end, 2);
});

test("a candidate has one span unless the test gives it syllables", () => {
    const host = createHost();
    const plain = host.addSegment({ start: 1, end: 4, candidates: [{ text: "abc" }] }).selectedCandidate;
    assert.deepEqual(plain.syllables, [{ start: 1, end: 4 }]);

    const parsed = host.addSegment({
        start: 1,
        end: 4,
        candidates: [{ text: "abc", syllables: [{ start: 1, end: 2 }, { start: 2, end: 4 }] }],
    }).selectedCandidate;
    assert.deepEqual(parsed.syllables, [{ start: 1, end: 2 }, { start: 2, end: 4 }]);

    const unknown = host.addSegment({ start: 1, end: 4, candidates: [{ text: "abc", syllables: null }] }).selectedCandidate;
    assert.equal(unknown.syllables, null);
});

test("a composition unions the selected candidates with the segment bounds", () => {
    const host = createHost();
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
    const composition = host.context.composition;
    assert.deepEqual(composition.syllables, [
        { start: 0, end: 2 },
        { start: 2, end: 4 },
        { start: 4, end: 6 },
    ]);
    assert.equal(composition.currentStart, 2);
    assert.equal(composition.currentEnd, 6);
    assert.equal(composition.hasFinishedComposition(), false);
    assert.equal(host.context.confirmedPos, 2);
});

test("config reads nested paths and reports absent values", () => {
    const host = createHost({
        config: { key_binder: { drop_cand: "Control+d" }, partial_commit: { control_digits: false } },
    });
    const config = host.engine.schema.config;
    assert.equal(config.getString("key_binder/drop_cand"), "Control+d");
    assert.equal(config.getBool("partial_commit/control_digits"), false);
    assert.equal(config.getInt("key_binder/drop_cand"), undefined);
    assert.equal(config.get("missing/path"), undefined);
    assert.deepEqual(config.get("key_binder"), { drop_cand: "Control+d" });
    assert.equal(config.getListSize("missing"), 0);
});

test("context actions emit events and keep commit history", () => {
    const host = createHost();
    const context = host.context;
    const updates = [];
    const commits = [];
    context.on("update", () => updates.push(context.input));
    context.on("commit", () => commits.push(context.getCommitText()));

    host.compose({ input: "ni", segments: [{ start: 0, end: 2, candidates: [{ text: "你" }] }] });
    assert.equal(context.hasMenu(), true);
    assert.equal(context.isComposing(), true);
    assert.equal(context.getSelectedCandidate().text, "你");
    assert.equal(context.getScriptText(), "ni");

    context.pushInput("h");
    assert.equal(context.input, "nih");
    assert.equal(context.commit(), true);
    assert.deepEqual(host.committed, ["你h"]);
    assert.deepEqual(commits, ["你h"]);
    assert.equal(context.input, "");
    assert.equal(context.commitHistory.at(-1).text, "你h");
    assert.deepEqual(updates, ["nih", ""]);
});

test("highlight moves the selection and emits update, not select", () => {
    const host = createHost();
    const context = host.context;
    const events = [];
    context.on("update", () => events.push("update"));
    context.on("select", () => events.push("select"));
    host.compose({
        input: "a",
        segments: [{
            start: 0,
            end: 1,
            status: "guess",
            candidates: [{ text: "甲" }, { text: "乙" }],
        }],
    });
    const segment = context.segments[0];

    assert.equal(context.highlight(1), true);
    assert.equal(segment.selectedIndex, 1);
    assert.equal(segment.status, "guess");
    assert.deepEqual(events, ["update"]);

    // The same index, or an index past the end that clamps to it, is unchanged.
    assert.equal(context.highlight(1), false);
    assert.equal(context.highlight(99), false);
    assert.deepEqual(events, ["update"]);

    assert.equal(context.highlight(0), true);
    assert.equal(segment.selectedIndex, 0);
    assert.deepEqual(events, ["update", "update"]);
});

test("context subscriptions accept a phase order", () => {
    const host = createHost();
    const context = host.context;
    assert.throws(
        () => context.on("select", () => {}, "before"),
        /options must be an object/,
    );
    assert.throws(
        () => context.on("select", () => {}, { order: "during" }),
        /'before' or 'after'/,
    );
    assert.throws(
        () => context.on("select", () => {}, { order: 1 }),
        /'before' or 'after'/,
    );

    const seen = [];
    context.on("select", () => seen.push("after"), { order: "after" });
    context.on("select", () => seen.push("before"), { order: "before" });
    context.on("select", () => seen.push("default"));
    context.on("select", () => seen.push("between"), null);
    host.compose({
        input: "a",
        segments: [{ start: 0, end: 1, candidates: [{ text: "甲" }] }],
    });
    assert.equal(context.select(0), true);
    assert.deepEqual(seen, ["before", "after", "default", "between"]);
});

test("a subscription dies with its component", () => {
    let hits = 0;
    const module = {
        create({ engine }) {
            engine.context.on("optionUpdate", () => {
                hits += 1;
            });
            return {};
        },
    };
    const host = createHost();
    const component = host.translator(module, { name: "subscriber" });
    host.context.setOption("first", true);
    assert.equal(hits, 1);
    component.dispose();
    host.context.setOption("first", false);
    assert.equal(hits, 1);
});

test("store keeps JSON values, copies them and survives __proto__", () => {
    const name = `host_store_${process.pid}`;
    const values = store(name);
    values.clear();

    values.set("word", { text: "remembered", count: 2 });
    values.set("other", [1, null, true]);
    assert.equal(values.delete("other"), true);
    assert.equal(values.delete("other"), false);
    assert.deepEqual(values.keys(), ["word"]);

    const word = values.get("word");
    word.count = 9;
    assert.equal(values.get("word").count, 2);

    assert.throws(() => values.set("function", () => 1), TypeError);
    const cycle = {};
    cycle.self = cycle;
    assert.throws(() => values.set("cycle", cycle), TypeError);

    values.set("__proto__", { polluted: true });
    const entries = values.entries();
    assert.equal(Object.getPrototypeOf(entries), null);
    assert.equal({}.polluted, undefined);
    assert.equal(entries["__proto__"].polluted, true);
    assert.ok(fs.existsSync(path.join(userDataDir, "js-store", `${name}.json`)));

    values.clear();
    assert.deepEqual(values.keys(), []);
});

test("getInstallationId re-reads installation.yaml on every call", () => {
    const file = path.join(userDataDir, "installation.yaml");
    fs.rmSync(file, { force: true });
    try {
        assert.equal(getInstallationId(), null);
        fs.writeFileSync(file, "\uFEFFinstallation_id: \"first-id\" # note\r\n");
        assert.equal(getInstallationId(), "first-id");
        fs.writeFileSync(file, "installation_id: 'second-id'\n");
        assert.equal(getInstallationId(), "second-id");
        fs.writeFileSync(file, "installation_id: \"\"\n");
        assert.equal(getInstallationId(), null);
        fs.writeFileSync(file, "installation_id: [a]\n");
        assert.equal(getInstallationId(), null);
        fs.writeFileSync(file, "installation_id: [unclosed\n");
        assert.equal(getInstallationId(), null);
        fs.rmSync(file);
        assert.equal(getInstallationId(), null);
    } finally {
        fs.rmSync(file, { force: true });
    }
});

test("componentData keeps private files per scope and lists them", () => {
    const name = `host_component_data_scopes_${process.pid}`;
    const first = componentData(createHost({ schemaId: "alpha" }).engine, { name });
    const second = componentData(createHost({ schemaId: "beta" }).engine, { name });
    const user = componentData(createHost({ schemaId: "alpha" }).engine, {
        name,
        scope: "user",
    });

    first.writeText("nested/notes.txt", "你好\n");
    first.writeText("top.txt", "top");
    second.writeText("top.txt", "beta");
    user.writeText("top.txt", "user");
    const temporary = path.join(userDataDir, "js-data", "schema", "alpha", name, ".tmp");
    fs.mkdirSync(temporary, { recursive: true });
    fs.writeFileSync(path.join(temporary, "leftover"), "hidden");

    assert.equal(first.readText("nested/notes.txt"), "你好\n");
    assert.equal(second.readText("top.txt"), "beta");
    assert.equal(user.readText("top.txt"), "user");
    assert.deepEqual(first.list(), ["nested/notes.txt", "top.txt"]);
    assert.deepEqual(first.list("nested/"), ["nested/notes.txt"]);
    assert.equal(first.exists("nested/notes.txt"), true);
    assert.equal(first.exists("nested/missing.txt"), false);
    assert.equal(first.readText("missing.txt"), null);
    assert.equal(first.readBytes("missing.txt"), null);
    assert.equal(first.remove("nested/notes.txt"), true);
    assert.equal(first.remove("nested/notes.txt"), false);
    assert.deepEqual(first.list(), ["top.txt"]);
    assert.throws(() => new ComponentData(), TypeError);
    assert.equal(first instanceof ComponentData, true);
});

test("componentData round-trips bytes and rejects escapes and bad UTF-8", () => {
    const name = `host_component_data_bytes_${process.pid}`;
    const data = componentData(createHost().engine, { name });

    data.writeBytes("blob.bin", new Uint8Array([0, 255, 1, 128]));
    const bytes = data.readBytes("blob.bin");
    assert.deepEqual([...bytes], [0, 255, 1, 128]);
    bytes[0] = 9;
    assert.deepEqual([...data.readBytes("blob.bin")], [0, 255, 1, 128]);

    const buffer = new Uint8Array([4, 5, 6]).buffer;
    data.writeBytes("buffer.bin", buffer);
    assert.deepEqual([...data.readBytes("buffer.bin")], [4, 5, 6]);
    assert.throws(() => data.writeBytes("blob.bin", new Uint16Array(1)), TypeError);
    assert.deepEqual([...data.readBytes("blob.bin")], [0, 255, 1, 128]);

    data.writeBytes("bad.utf8", new Uint8Array([255, 254]));
    assert.throws(() => data.readText("bad.utf8"), /not valid UTF-8/);

    assert.throws(() => data.readText("../escape.txt"), /path segment|relative path/);
    assert.throws(() => data.readText("/escape.txt"), /relative path/);
    assert.throws(() => data.readText("a\\b.txt"), /plain path segment/);
    assert.throws(() => data.readText(".tmp/file.txt"), /reserved/);
    assert.throws(() => data.list("../"), /path segment|list prefix/);
    assert.throws(() => componentData(createHost().engine, { name: "../name" }), /plain path segment/);
    assert.throws(() => componentData(createHost().engine, { name, scope: "other" }), /scope/);
    assert.throws(() => componentData(null, { name }), TypeError);
    assert.throws(() => componentData(createHost().engine), TypeError);
});

test("shared state is one object per host and has no prototype", () => {
    const first = createHost();
    const second = createHost();
    first.engine.shared.marker = "seen";
    assert.equal(first.engine.shared["__proto__"], undefined);
    assert.equal(Object.getPrototypeOf(first.engine.shared), null);
    assert.equal(second.engine.shared.marker, undefined);
});

test("translators and filters get their defaults", () => {
    const host = createHost();
    const translator = host.translator(
        {
            *translate(input) {
                yield input;
                yield { text: `${input}!`, quality: 2 };
            },
        },
        { name: "echo" },
    );
    const translated = translator.query("hi");
    assert.deepEqual(translated.map((candidate) => candidate.text), ["hi", "hi!"]);
    assert.equal(translated[0].type, "echo");
    assert.equal(translated[1].quality, 2);

    const passthrough = host.filter({}, { name: "noop" });
    assert.deepEqual(passthrough.apply(translated).map((candidate) => candidate.text), ["hi", "hi!"]);

    const suppressed = host.filter({ *filter() {} }, { name: "drop" });
    assert.deepEqual(suppressed.apply(translated), []);

    const gated = host.filter(
        {
            tagsMatch: (segment) => segment.hasTag("keep"),
            *filter(translation) {
                yield* [...translation].slice(0, 1);
            },
        },
        { name: "gated" },
    );
    const segment = host.addSegment({ start: 0, end: 2, candidates: [] });
    assert.deepEqual(gated.apply(translated, segment).map((candidate) => candidate.text), ["hi", "hi!"]);
    segment.addTag("keep");
    assert.deepEqual(gated.apply(translated, segment).map((candidate) => candidate.text), ["hi"]);
});

test("keys carry the modifiers a processor reads", () => {
    const control = key("Control+1");
    assert.equal(control.keycode, 0x31);
    assert.equal(control.ctrl, true);
    assert.equal(control.shift, false);
    assert.equal(control.repr, "Control+1");
    assert.equal(key("space").keycode, 0x20);
    assert.equal(key("bracketleft").keycode, 0x5b);
    assert.equal(key("Return").keycode, 0xff0d);
    assert.equal(key("Control+d", { release: true }).release, true);
    assert.equal(control.modifier & KeyModifier.Control, KeyModifier.Control);
    assert.equal(Object.isFrozen(KeyModifier), true);
});

test("a component can be given a schema to switch to", () => {
    const host = createHost({
        schemas: { first: { config: { value: 1 } }, second: { config: { value: 2 } } },
        schemaId: "first",
    });
    assert.equal(host.engine.schema.config.getInt("value"), 1);
    host.engine.applySchema("second");
    assert.equal(host.engine.schema.config.getInt("value"), 2);
    assert.throws(() => host.engine.applySchema("missing"), /unknown schema/);
});

test("a segmentor receives the segmentation and returns its result", () => {
    const host = createHost();
    host.compose({ input: "abc", segments: [{ start: 0, end: 2, candidates: [] }] });
    const segmentor = host.segmentor(
        {
            segment({ input, segments, currentStart, currentEnd }) {
                assert.equal(input, "abc");
                assert.equal(segments.length, 1);
                return { segments: [{ start: currentStart, end: currentEnd }], stop: true };
            },
        },
        { name: "whole" },
    );
    assert.deepEqual(segmentor.segment(), { segments: [{ start: 0, end: 2 }], stop: true });
});

test("entries the host cannot provide fail loudly", () => {
    const host = createHost();
    assert.throws(() => parseKey("a"), /not available in the JavaScript test host/);
    assert.throws(() => dictionary("luna"), /compiled table/);
    assert.throws(() => opencc("t2s.json"), /OpenCC dictionaries/);
    assert.throws(() => new Opencc(), TypeError);
    assert.throws(() => schema("luna_pinyin"), /deployed schema configs/);
    assert.throws(() => configFile("preferences.yaml"), /YAML config parser/);
    assert.throws(() => new ConfigFile(), TypeError);
    assert.throws(() => host.engine.processKey("a"), /native processor chain/);
    assert.throws(() => host.context.reopenPreviousSegment(), /segment lifecycle/);
});

test("reverse reads the table a host registers", () => {
    createHost({ reverse: { force_reverse: { "你": "ni;NI", "好": "hao" } } });
    const dictionary = reverse("force_reverse");
    assert.equal(dictionary.lookup("你"), "ni;NI");
    assert.equal(dictionary.lookup("missing"), null);
    assert.throws(() => reverse("unregistered"), /no reverse table named/);
});
