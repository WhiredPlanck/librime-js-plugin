// SPDX-License-Identifier: GPL-3.0-only
// A small schema-scoped sharded pin table, following the storage layout used
// by rime-snow-pinyin's fixed-word overrides. One module serves the processor
// and filter roles; both share one cache through engine.shared.
//
//   engine/processors: - js_processor@sharded_pins
//   engine/filters:    - js_filter@sharded_pins
//
// Ctrl+t toggles a pin for the selected candidate, Ctrl+minus and Ctrl+equal
// move it. Pins are split into 32 hash buckets under the schema's private
// <userDataDir>/js-data/schema/<schemaId>/sharded_pins/ directory, so changing
// one code rewrites only that bucket. This is the componentData counterpart to
// user_pin's single store() JSON record for larger per-code tables.

import { componentData } from "rime";

const BUCKETS = 32;

function bucketOf(code) {
    let hash = 2166136261;
    for (let i = 0; i < code.length; i++) {
        hash ^= code.charCodeAt(i);
        hash = Math.imul(hash, 16777619);
    }
    return (hash >>> 0) % BUCKETS;
}

function shardPath(bucket) {
    return `shards/${String(bucket).padStart(2, "0")}.json`;
}

function parseShard(text) {
    const entries = new Map();
    if (!text) return entries;
    const rows = JSON.parse(text);
    if (!Array.isArray(rows)) {
        throw new Error("sharded_pins shard must be a JSON array");
    }
    for (const row of rows) {
        if (!Array.isArray(row) || row.length !== 2 || typeof row[0] !== "string" ||
            !Array.isArray(row[1])) {
            throw new Error("sharded_pins shard has an invalid entry");
        }
        const words = row[1].filter((word) => typeof word === "string");
        if (words.length > 0) entries.set(row[0], words);
    }
    return entries;
}

function serializeShard(entries) {
    return `${JSON.stringify([...entries].sort(([a], [b]) => a.localeCompare(b)))}\n`;
}

function openState(engine) {
    const schemaId = engine.schema.schemaId;
    let state = engine.shared.shardedPins;
    if (!state || state.schemaId !== schemaId) {
        state = { schemaId, buckets: new Map() };
        engine.shared.shardedPins = state;
    }
    return state;
}

function bucketEntries(state, data, bucket) {
    let entries = state.buckets.get(bucket);
    if (!entries) {
        entries = parseShard(data.readText(shardPath(bucket)));
        state.buckets.set(bucket, entries);
    }
    return entries;
}

function pinsFor(state, data, code) {
    const words = bucketEntries(state, data, bucketOf(code)).get(code);
    return Array.isArray(words) ? [...words] : [];
}

function savePins(state, data, code, words) {
    const bucket = bucketOf(code);
    const entries = bucketEntries(state, data, bucket);
    if (words.length > 0) entries.set(code, [...words]);
    else entries.delete(code);
    data.writeText(shardPath(bucket), serializeShard(entries));
}

export function create({ engine, kind, namespace }) {
    const context = engine.context;
    const config = engine.schema.config;
    const data = componentData(engine, { name: "sharded_pins" });
    const state = openState(engine);

    const currentCode = () => {
        const segment = context.segment ?? context.composition.back;
        return segment
            ? context.input.slice(segment.start, segment.end)
            : "";
    };

    if (kind === "processor") {
        const max = config.getInt(`${namespace}/max`) ?? 8;
        const actions = {
            [config.getString(`${namespace}/toggle`) ?? "Control+t"]: "toggle",
            [config.getString(`${namespace}/up`) ?? "Control+minus"]: "up",
            [config.getString(`${namespace}/down`) ?? "Control+equal"]: "down",
        };

        return {
            process(key) {
                const action = actions[key.repr];
                if (key.release || !action || !context.hasMenu()) return "noop";
                const selected = context.getSelectedCandidate();
                const code = currentCode();
                if (!selected || !code) return "noop";
                const pins = pinsFor(state, data, code);
                if (action === "toggle") {
                    const at = pins.indexOf(selected.text);
                    if (at >= 0) pins.splice(at, 1);
                    else {
                        pins.unshift(selected.text);
                        if (pins.length > max) pins.length = max;
                    }
                    savePins(state, data, code, pins);
                    context.refreshNonConfirmedComposition();
                    return "accepted";
                }
                const at = pins.indexOf(selected.text);
                const next = at + (action === "up" ? -1 : 1);
                if (at < 0 || next < 0 || next >= pins.length) return "noop";
                [pins[at], pins[next]] = [pins[next], pins[at]];
                savePins(state, data, code, pins);
                context.refreshNonConfirmedComposition();
                context.highlight(next);
                return "accepted";
            },
        };
    }

    const indicator = config.getString(`${namespace}/indicator`) ?? "📌";
    return {
        *filter(translation) {
            const code = currentCode();
            if (code) {
                const segment = context.segment ?? context.composition.back;
                for (const text of pinsFor(state, data, code)) {
                    yield {
                        text,
                        type: "pinned",
                        comment: indicator,
                        preedit: code,
                        start: segment.start,
                        end: segment.end,
                    };
                }
            }
            yield* translation;
        },
    };
}
