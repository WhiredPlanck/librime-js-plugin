import test from "node:test";
import assert from "node:assert/strict";

import { store } from "rime";
import { createHost } from "./harness.js";

import * as calculator from "../../sample/js/calculator_translator.js";
import * as coldWordDrop from "../../sample/js/cold_word_drop.js";
import * as dateSegmentor from "../../sample/js/date_segmentor.js";
import * as dateTranslator from "../../sample/js/date_translator.js";
import * as partialCommit from "../../sample/js/partial_commit.js";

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
