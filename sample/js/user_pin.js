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
    const pins = values.get(PINS_KEY);
    return pins && typeof pins === "object" && !Array.isArray(pins)
        ? pins
        : {};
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

export function create({ engine, kind, namespace }) {
    const context = engine.context;
    const config = engine.schema.config;
    const values = store(STORE_NAME);
    const indicator = config.getString(`${namespace}/indicator`) ?? "📌";
    const max = config.getInt(`${namespace}/max`) ?? 8;
    const infix = config.getString(`${namespace}/infix`) ?? "//";
    const escaped = infix.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
    const editPattern = new RegExp(`^([A-Za-z]+)${escaped}(.+)$`);
    const promptPattern = new RegExp(`^([A-Za-z]+)${escaped}`);
    const prompt = config.getString(`${namespace}/prompt`) ?? "〔加词〕";

    if (kind === "processor") {
        const toggleKey = config.getString(`${namespace}/toggle`) ?? "Control+t";
        const upKey = config.getString(`${namespace}/up`) ?? "Control+minus";
        const downKey = config.getString(`${namespace}/down`) ?? "Control+equal";
        const actions = {
            [toggleKey]: "toggle",
            [upKey]: "up",
            [downKey]: "down",
        };

        const currentCode = () => {
            const segment = context.segment ?? context.composition.back;
            return segment
                ? context.input.slice(segment.start, segment.end)
                : "";
        };

        return {
            process(key) {
                const action = actions[key.repr];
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
                const segment = context.segment;
                const code = segment
                    ? context.input.slice(segment.start, segment.end)
                    : "";
                const pins = code ? readPins(values)[code] : null;
                if (Array.isArray(pins)) {
                    for (const text of pins) {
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

    if (kind === "translator") {
        const updatePrompt = () => {
            const segment = context.composition.back;
            if (!segment) return;
            const match = promptPattern.exec(context.input);
            if (match) {
                segment.setPrompt(`${prompt} | ${match[1]}`);
            } else if (segment.prompt.startsWith(prompt)) {
                segment.setPrompt("");
            }
        };

        context.on("update", updatePrompt);
        context.on("select", updatePrompt);
        context.on("commit", () => {
            const match = editPattern.exec(context.input);
            if (!match) return;
            const text = context.getCommitText();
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
