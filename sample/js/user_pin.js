// SPDX-License-Identifier: GPL-3.0-only
// A small user pin manager, inspired by rime-moran's pin processor, filter and
// panacea translator. One module fills all three roles through `kind`.
//
//   engine/processors:  - js_processor@user_pin
//   engine/filters:     - js_filter@user_pin
//   engine/translators: - js_translator@user_pin
//
// Ctrl+t toggles a pin for the selected candidate, Ctrl+minus and Ctrl+equal
// move a pinned candidate. Typing `code//word` offers `word`; committing it
// pins `word` under `code` (and updates the prompt while it is being typed).
//
// The original keeps its pins in a LevelDb database. This sample stores the
// same small per-code lists as one JSON record through rime.store, so the
// processor, filter and translator share persistence without a native module.

import { store } from "rime";

const STORE_NAME = "user_pin";
const PINS_KEY = "pins";

function readPins(values) {
    const stored = values.get(PINS_KEY);
    const pins = Object.create(null);
    if (!stored || typeof stored !== "object" || Array.isArray(stored)) {
        return pins;
    }
    for (const code of Object.keys(stored)) {
        if (!Array.isArray(stored[code])) continue;
        const words = stored[code].filter((word) => typeof word === "string");
        if (words.length > 0) pins[code] = words;
    }
    return pins;
}

function togglePin(values, code, text, max) {
    const pins = readPins(values);
    const list = Array.isArray(pins[code]) ? pins[code] : [];
    const at = list.indexOf(text);
    if (at >= 0) {
        list.splice(at, 1);
    } else {
        list.unshift(text);
        if (list.length > max) list.length = max;
    }
    if (list.length > 0) pins[code] = list;
    else delete pins[code];
    values.set(PINS_KEY, pins);
}

function movePin(values, code, text, delta) {
    const pins = readPins(values);
    const list = pins[code];
    if (!Array.isArray(list)) return false;
    const at = list.indexOf(text);
    const next = at + delta;
    if (at < 0 || next < 0 || next >= list.length) return false;
    [list[at], list[next]] = [list[next], list[at]];
    pins[code] = list;
    values.set(PINS_KEY, pins);
    return true;
}

function nonEmptySetting(config, key, fallback) {
    const value = config.getString(key);
    return typeof value === "string" && value.length > 0 ? value : fallback;
}

function maxSetting(config, key, fallback) {
    const value = config.getInt(key);
    return Number.isInteger(value) && value >= 0 ? value : fallback;
}

function activeSegment(context) {
    return context.segment ?? context.composition.back ?? null;
}

export function create({ engine, kind, namespace }) {
    const context = engine.context;
    const config = engine.schema.config;
    const values = store(STORE_NAME);
    const indicator = config.getString(`${namespace}/indicator`) ?? "📌";
    const max = maxSetting(config, `${namespace}/max`, 8);
    const infix = nonEmptySetting(config, `${namespace}/infix`, "//");
    const escaped = infix.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
    const editPattern = new RegExp(`^([A-Za-z]+)${escaped}(.+)$`);
    const promptPattern = new RegExp(`^([A-Za-z]+)${escaped}`);
    const prompt = nonEmptySetting(config, `${namespace}/prompt`, "〔加词〕");

    if (kind === "processor") {
        const toggleKey = nonEmptySetting(
            config, `${namespace}/toggle`, "Control+t");
        const upKey = nonEmptySetting(
            config, `${namespace}/up`, "Control+minus");
        const downKey = nonEmptySetting(
            config, `${namespace}/down`, "Control+equal");
        const actions = new Map([
            [toggleKey, "toggle"],
            [upKey, "up"],
            [downKey, "down"],
        ]);

        const currentCode = () => {
            const segment = activeSegment(context);
            return segment
                ? context.input.slice(segment.start, segment.end)
                : "";
        };

        return {
            process(key) {
                const action = actions.get(key.repr);
                if (key.release || !action || !context.hasMenu()) return "noop";
                const selected = context.getSelectedCandidate();
                const code = currentCode();
                if (!selected || !code) return "noop";
                if (action === "toggle") {
                    togglePin(values, code, selected.text, max);
                    context.refreshNonConfirmedComposition();
                    return "accepted";
                }
                const delta = action === "up" ? -1 : 1;
                if (!movePin(values, code, selected.text, delta)) return "noop";
                const index = (readPins(values)[code] ?? []).indexOf(selected.text);
                context.refreshNonConfirmedComposition();
                context.highlight(index);
                return "accepted";
            },
        };
    }

    if (kind === "filter") {
        return {
            *filter(translation) {
                const segment = activeSegment(context);
                const code = segment
                    ? context.input.slice(segment.start, segment.end)
                    : "";
                const pins = code ? readPins(values)[code] : null;
                const seen = new Set();
                if (Array.isArray(pins)) {
                    for (const text of pins) {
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

    if (kind === "translator") {
        const updatePrompt = () => {
            const segment = activeSegment(context);
            if (!segment) return;
            const input = context.input.slice(segment.start, segment.end);
            const match = promptPattern.exec(input);
            if (match) {
                segment.setPrompt(`${prompt} | ${match[1]}`);
            } else if (segment.prompt.startsWith(prompt)) {
                segment.setPrompt("");
            }
        };

        context.on("update", updatePrompt);
        context.on("select", updatePrompt);
        context.on("commit", () => {
            const segment = activeSegment(context);
            if (!segment) return;
            const input = context.input.slice(segment.start, segment.end);
            const match = editPattern.exec(input);
            if (!match) return;
            const text = segment.selectedCandidate?.text ?? match[2];
            if (text) togglePin(values, match[1], text, max);
        });

        return {
            *translate(input) {
                const match = editPattern.exec(input);
                if (!match) return;
                yield {
                    text: match[2],
                    type: "pin_tip",
                    comment: `➕${indicator}`,
                    preedit: input,
                    quality: 1000,
                };
            },
        };
    }

    return {};
}
