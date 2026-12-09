// Port of rime-ice's cold_word_drop filter and processor. One module serves
// both roles: the schema names it once in processors and once in filters.
//
// The Lua version writes Lua tables to files beside the schema. This port uses
// rime.store, so the same records survive a restart without a file format of
// its own.

import { store } from "rime";

const DROP = "drop";
const HIDE = "hide";
const REDUCE = "reduce";

function read(store, name, fallback) {
    const text = store.get(name);
    if (!text) return fallback;
    try {
        return JSON.parse(text);
    } catch {
        return fallback;
    }
}

function write(store, name, value) {
    store.set(name, JSON.stringify(value));
}

function add(list, value) {
    if (!list.includes(value)) list.push(value);
}

function removeSpaces(text) {
    return text.replace(/ /g, "");
}

function cleanName(name) {
    return name.replace(/^\*/, "");
}

export function create({ engine, name, kind }) {
    const context = engine.context;
    const config = engine.schema.config;
    const section = cleanName(name);
    const values = store("cold_word_drop");

    if (kind === "processor") {
        const dropKey =
            config.getString("key_binder/drop_cand") ?? "Control+d";
        const hideKey =
            config.getString("key_binder/hide_cand") ?? "Control+x";
        const reduceKey =
            config.getString("key_binder/turn_down_cand") ??
            config.getString("key_binder/reduce_freq_cand") ?? "Control+j";
        const actions = {
            [dropKey]: "drop",
            [hideKey]: "hide",
            [reduceKey]: "reduce",
        };

        return {
            process(key) {
                const action = actions[key.repr];
                if (!action || !context.hasMenu()) return "noop";
                const candidate = context.getSelectedCandidate();
                if (!candidate) return "noop";
                const word = removeSpaces(candidate.text);
                const code = removeSpaces(context.getScriptText());
                if (action === "drop") {
                    const words = read(values, DROP, []);
                    add(words, word);
                    write(values, DROP, words);
                } else {
                    const words = read(values, action, {});
                    const codes = words[word] ?? [];
                    add(codes, code);
                    words[word] = codes;
                    write(values, action, words);
                }
                context.refreshNonConfirmedComposition();
                return "accepted";
            },
        };
    }

    const reduceIndex = config.getInt("cold_word_reduce/idx") ?? 4;
    return {
        *filter(translation) {
            const dropped = read(values, DROP, []);
            const hidden = read(values, HIDE, {});
            const reduced = read(values, REDUCE, {});
            const input = removeSpaces(context.input);
            const held = [];
            let remaining = reduceIndex;
            for (const candidate of translation) {
                const text = removeSpaces(candidate.text);
                const code = removeSpaces(candidate.preedit) || input;
                const isDropped = dropped.includes(text);
                const isHidden = hidden[text]?.includes(code) ?? false;
                const isReduced = reduced[text]?.includes(code) ?? false;
                if (remaining > 1) {
                    if (isReduced) {
                        held.push(candidate);
                    } else if (!isDropped && !isHidden) {
                        yield candidate;
                        remaining -= 1;
                    }
                } else if (!isDropped && !isHidden) {
                    held.push(candidate);
                }
                if (held.length >= 180) break;
            }
            for (const candidate of held) yield candidate;
        },
    };
}