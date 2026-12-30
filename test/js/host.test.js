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

function captureErrors(action) {
    const errors = [];
    const original = console.error;
    console.error = (...args) => errors.push(args.join(" "));
    try {
        return { result: action(), errors };
    } finally {
        console.error = original;
    }
}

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
    assert.throws(() => candidate.with({ text: 1 }), /text must be a string/);
    assert.throws(() => candidate.with({ comment: null }), /comment must be a string/);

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

    const rich = createHost({
        config: {
            labels: ["first", "second"],
            text_number: "0012",
            number: "12",
            flag: "true",
            empty: "",
        },
    }).engine.schema.config;
    assert.equal(rich.getString("labels/@0"), "first");
    assert.equal(rich.getInt("labels/0"), undefined);
    assert.equal(rich.get("labels/1"), "second");
    assert.equal(rich.get("text_number"), "0012");
    assert.equal(rich.get("number"), 12);
    assert.equal(rich.getInt("number"), 12);
    assert.equal(rich.getDouble("labels/@0"), undefined);
    assert.equal(rich.getBool("flag"), true);
    assert.equal(rich.getBool("number"), undefined);
    assert.equal(rich.getString("number"), "12");
    assert.equal(rich.get("empty"), null);
    assert.equal(rich.isNull("empty"), true);
    assert.equal(rich.isList("labels"), true);
    assert.equal(rich.isMap("labels/@0"), false);
    assert.equal(rich.set("labels/@0", "x"), true);
    assert.equal(rich.get("labels/@0"), "x");
    rich.set("__proto__", { polluted: true });
    assert.equal(rich.get("__proto__/polluted"), true);
    assert.equal({}.polluted, undefined);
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
    assert.equal(key("Hyper+a").modifier & KeyModifier.Hyper, KeyModifier.Hyper);
    assert.equal(key("Meta+a").modifier & KeyModifier.Meta, KeyModifier.Meta);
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

test("host handlers keep their scope and use documented fallbacks", () => {
    const what = captureErrors(() => {
        const host = createHost();
        const context = host.context;
        const commits = [];
        const translator = host.translator({
            create({ engine }) {
                engine.context.on("update", () => {
                    engine.context.on("commit", () => commits.push("nested"));
                });
                return {
                    *translate() {
                        const segment = engine.context.segment;
                        yield "first";
                        throw new Error("translation failed");
                    },
                };
            },
        }, { name: "failing_translator" });
        const segment = host.addSegment({ start: 0, end: 1, candidates: [] });
        assert.deepEqual(translator.query("a", segment).map((c) => c.text), ["first"]);

        host.compose({ input: "a", segments: [{ start: 0, end: 1, candidates: [{ text: "甲" }] }] });
        host.update();
        host.context.commit();
        assert.deepEqual(commits, ["nested"]);
        translator.dispose();
        host.compose({ input: "a", segments: [{ start: 0, end: 1, candidates: [{ text: "甲" }] }] });
        host.context.commit();
        assert.deepEqual(commits, ["nested"]);

        const filter = host.filter({
            *filter() {
                yield "ignored";
                throw new Error("filter failed");
            },
        }, { name: "failing_filter" });
        assert.deepEqual(filter.apply([{ text: "upstream" }]).map((c) => c.text), ["upstream"]);

        const processor = host.processor({
            process() { return "bogus"; },
        }, { name: "bad_processor" });
        assert.equal(processor.process("a"), "noop");

        const segmentor = host.segmentor({
            segment() { throw new Error("segment failed"); },
        }, { name: "bad_segmentor" });
        assert.equal(segmentor.segment(), undefined);

        const invalid = host.translator({
            *translate() {
                yield "ok";
                yield 1;
                yield "never";
            },
        }, { name: "invalid_candidate" });
        assert.deepEqual(invalid.query("x").map((c) => c.text), ["ok"]);

        const disabled = host.translator({
            create() { throw new Error("create failed"); },
        }, { name: "disabled" });
        assert.deepEqual(disabled.query("x"), []);

        const updates = [];
        const disposing = host.filter({
            create({ engine }) {
                engine.context.on("update", () => updates.push("ran"));
                return { dispose() { throw new Error("dispose failed"); } };
            },
        }, { name: "disposing" });
        disposing.dispose();
        disposing.dispose();
        context.pushInput("y");
        assert.deepEqual(updates, []);

        const seen = [];
        context.on("update", () => {
            seen.push("first");
            throw new Error("event failed");
        });
        context.on("update", () => seen.push("second"));
        context.pushInput("x");
        assert.deepEqual(seen, ["first", "second"]);
        return context;
    });
    assert.ok(what.result);
    assert.equal(what.errors.length, 8);
    assert.ok(what.errors.every((message) => /failed|bogus|translation|expects a string|candidate spec/.test(message)));
});

test("context callback permissions match native entry points", () => {
    const { result: host, errors } = captureErrors(() => {
        const host = createHost();
        host.compose({ input: "a", segments: [{ start: 0, end: 1, candidates: [{ text: "甲" }] }] });
        const context = host.context;
        const restricted = host.translator({
            *translate() {
                context.refreshNonConfirmedComposition();
                yield "ok";
            },
        }, { name: "restricted_context" });
        assert.deepEqual(restricted.query("a").map((c) => c.text), []);

        const before = [];
        const after = [];
        context.on("select", () => {
            try { context.setInput("before"); }
            catch (error) { before.push(error.message); }
        }, { order: "before" });
        context.on("select", () => {
            context.setInput("after");
            after.push(context.input);
        }, { order: "after" });
        assert.equal(context.select(0), true);
        assert.match(before[0], /only available to a processor or an after-select callback/);
        assert.deepEqual(after, ["after"]);

        const optionErrors = [];
        let refreshed = false;
        context.on("optionUpdate", () => {
            try { context.refreshNonConfirmedComposition(); }
            catch (error) { optionErrors.push(error.message); }
        }, { order: "before" });
        context.on("optionUpdate", () => {
            refreshed = context.refreshNonConfirmedComposition();
        }, { order: "after" });
        context.setOption("test", true);
        assert.match(optionErrors[0], /after option\/property callback/);
        assert.equal(refreshed, true);

        const processor = host.processor({
            process() {
                context.refreshNonConfirmedComposition();
                context.clearNonConfirmedComposition();
                context.setInput("work");
                context.setCaretPos(1);
                return "accepted";
            },
        }, { name: "permitted" });
        host.compose({ input: "a", segments: [{ start: 0, end: 1, candidates: [{ text: "甲" }] }] });
        assert.equal(processor.process("a"), "accepted");
        assert.equal(context.input, "work");
        assert.equal(context.caretPos, 1);
        return host;
    });
    assert.ok(host);
    assert.equal(errors.length, 1);
    assert.match(errors[0], /only available to a processor or an after option\/property callback/);
});

test("showOnEmpty creates a tagged placeholder after commit", () => {
    const host = createHost();
    const context = host.context;
    assert.throws(() => context.showOnEmpty(["prediction"]), /only available in a commit callback/);
    context.on("commit", () => {
        context.showOnEmpty(["prediction"]);
        context.showOnEmpty(["extra"]);
    });
    host.compose({
        input: "a",
        segments: [{ start: 0, end: 1, candidates: [{ text: "甲" }] }],
    });
    assert.equal(context.commit(), true);
    assert.equal(context.input, "");
    assert.equal(context.segments.length, 1);
    const placeholder = context.segments[0];
    assert.equal(placeholder.start, 0);
    assert.equal(placeholder.end, 0);
    assert.deepEqual(placeholder.tags.sort(), ["extra", "placeholder", "prediction"]);

    const translator = host.translator({
        *translate(input, segment) {
            if (!input && segment.hasTag("prediction")) yield "next";
        },
    }, { name: "prediction" });
    assert.deepEqual(translator.query("", placeholder).map((candidate) => candidate.text), ["next"]);

    const errors = [];
    const invalid = createHost();
    invalid.context.on("commit", () => {
        for (const tags of ["prediction", null, [1], [""]]) {
            try {
                invalid.context.showOnEmpty(tags);
            } catch (error) {
                errors.push(error.name);
            }
        }
        invalid.context.showOnEmpty();
        invalid.context.showOnEmpty(["valid"]);
    });
    invalid.compose({
        input: "a",
        segments: [{ start: 0, end: 1, candidates: [{ text: "甲" }] }],
    });
    assert.equal(invalid.context.commit(), true);
    assert.deepEqual(errors, ["TypeError", "TypeError", "TypeError", "TypeError"]);
    assert.deepEqual(invalid.context.segments[0].tags.sort(), ["placeholder", "valid"]);
});

test("context indices clamp and truncate like native bindings", () => {
    const host = createHost();
    host.compose({
        input: "ab",
        segments: [{ start: 0, end: 2, candidates: [{ text: "a" }, { text: "b" }] }],
    });
    const context = host.context;
    assert.equal(context.popInput(-1), true);
    assert.equal(context.input, "ab");
    assert.equal(context.deleteCandidate(-1), true);
    assert.equal(context.segments[0].getCandidateAt(0).text, "b");
    assert.equal(context.select(-1), true);
    assert.equal(context.segments[0].selectedIndex, 0);
    assert.equal(context.deleteCandidate(1.9), false);
});

test("componentData rejects symlinks out of its directory", () => {
    const suffix = `${process.pid}_${Date.now()}`;
    const root = path.join(userDataDir, "js-data", "user");
    const victim = path.join(root, `host_data_victim_${suffix}`);
    const attacker = path.join(root, `host_data_attacker_${suffix}`);
    const linked = path.join(root, `host_data_linked_${suffix}`);
    fs.mkdirSync(victim, { recursive: true });
    fs.mkdirSync(attacker, { recursive: true });
    fs.writeFileSync(path.join(victim, "secret.txt"), "secret");
    fs.symlinkSync(path.join(victim, "secret.txt"), path.join(attacker, "secret.txt"));
    fs.symlinkSync(victim, linked);
    try {
        const engine = createHost().engine;
        const fileLink = componentData(engine, {
            name: `host_data_attacker_${suffix}`,
            scope: "user",
        });
        assert.throws(() => fileLink.readText("secret.txt"),
            /inside the component data directory/);
        const directoryLink = componentData(engine, {
            name: `host_data_linked_${suffix}`,
            scope: "user",
        });
        assert.throws(() => directoryLink.readText("secret.txt"),
            /outside its boundary/);
    } finally {
        for (const target of [attacker, victim, linked]) {
            fs.rmSync(target, { recursive: true, force: true });
        }
    }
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
