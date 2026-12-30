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
        throw new Error("shard must be a JSON array");
    }
    for (const row of rows) {
        if (!Array.isArray(row) || row.length !== 2 ||
            typeof row[0] !== "string" || !Array.isArray(row[1])) {
            throw new Error("shard has an invalid entry");
        }
        const words = row[1].filter((word) => typeof word === "string");
        if (words.length > 0) entries.set(row[0], words);
    }
    return entries;
}

function serializeShard(entries) {
    const sorted = [...entries].sort(([a], [b]) =>
        a < b ? -1 : a > b ? 1 : 0);
    return `${JSON.stringify(sorted)}\n`;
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
    if (entries) return entries;
    const path = shardPath(bucket);
    const text = data.readText(path);
    try {
        entries = parseShard(text);
    } catch (error) {
        const reason = error instanceof Error ? error.message : String(error);
        console.warn(`sharded_pins: ignoring malformed ${path}: ${reason}`);
        entries = new Map();
    }
    state.buckets.set(bucket, entries);
    return entries;
}

function pinsFor(state, data, code) {
    const words = bucketEntries(state, data, bucketOf(code)).get(code);
    return Array.isArray(words) ? [...words] : [];
}

function savePins(state, data, code, words) {
    const bucket = bucketOf(code);
    const entries = bucketEntries(state, data, bucket);
    const next = new Map(entries);
    if (words.length > 0) next.set(code, [...words]);
    else next.delete(code);
    data.writeText(shardPath(bucket), serializeShard(next));
    state.buckets.set(bucket, next);
}

function nonEmptySetting(config, key, fallback) {
    const value = config.getString(key);
    return typeof value === "string" && value.length > 0 ? value : fallback;
}

function maxSetting(config, key, fallback) {
    const value = config.getInt(key);
    return Number.isInteger(value) && value >= 0 ? value : fallback;
}

export function create({ engine, kind, namespace }) {
    const context = engine.context;
    const config = engine.schema.config;
    const data = componentData(engine, { name: "sharded_pins" });
    const state = openState(engine);

    const activeSegment = () =>
        context.segment ?? context.composition.back ?? null;

    const currentCode = () => {
        const segment = activeSegment();
        return segment
            ? context.input.slice(segment.start, segment.end)
            : "";
    };

    if (kind === "processor") {
        const max = maxSetting(config, `${namespace}/max`, 8);
        const actions = new Map([
            [nonEmptySetting(config, `${namespace}/toggle`, "Control+t"),
             "toggle"],
            [nonEmptySetting(config, `${namespace}/up`, "Control+minus"),
             "up"],
            [nonEmptySetting(config, `${namespace}/down`, "Control+equal"),
             "down"],
        ]);

        return {
            process(key) {
                const action = actions.get(key.repr);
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
            const seen = new Set();
            if (code) {
                const segment = activeSegment();
                for (const text of pinsFor(state, data, code)) {
                    seen.add(text);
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
            for (const candidate of translation) {
                if (!seen.has(candidate.text)) yield candidate;
            }
        },
    };
}
