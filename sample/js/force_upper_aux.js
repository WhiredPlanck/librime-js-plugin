// SPDX-License-Identifier: GPL-3.0-only
// Port of Wanxiang's force_upper_aux: Tab applies the auxiliary code of the
// selected word to the syllables it covers, so the next lookup is exact.
//
// The first press locks the whole word: every syllable keeps its two-letter
// pinyin and gains the candidate's auxiliary code. The second press drops the
// last syllable from the lock, the third restores the full one, and so on;
// BackSpace unlocks and restores the input that was typed. The Lua original
// also tracks the first candidate seen at each syllable count, so the shorter
// lock starts from the word rime had offered earlier rather than from a prefix
// of the longest one; the update subscription keeps that memory.
//
// The auxiliary code comes from the schema's reverse dictionary: the part after
// `;` (or the whole code), letters only, first two letters, upper case. The
// dictionary is opened on first use and the codes are cached per character.
//
// Schema:
//   force_upper_aux:
//     hotkey: Tab
//   translator/dictionary: wanxiang_pro
//
// Wanxiang's `is_special_mode` is the tag test below: a segment that belongs to
// a converter or a symbol panel is left alone.

import { reverse } from "rime";

const SPECIAL_TAGS = [
    "number",
    "unicode",
    "punct",
    "calculator",
    "shijian",
    "super_symbol",
    "wanxiang_reverse",
];

function characters(text) {
    return Array.from(text);
}

function prefix(text, count) {
    return characters(text).slice(0, count).join("");
}

function isSpecialMode(context) {
    const segment = context.composition.back;
    return segment !== null && SPECIAL_TAGS.some((tag) => segment.hasTag(tag));
}

export function create({ engine }) {
    const context = engine.context;
    const config = engine.schema.config;
    const trigger = config.getString("force_upper_aux/hotkey") ?? "Tab";
    const dictionaryName = config.getString("translator/dictionary") ?? "wanxiang_pro";

    const auxCache = new Map();
    const historyFirst = new Map();
    let dictionary = null;
    let pressCount = 0;
    let cycling = false;
    let snapshotParts = [];
    let snapshotCurrentFull = "";
    let originalInput = "";
    let lastCandidateLength = 0;

    function auxCode(char) {
        if (auxCache.has(char)) return auxCache.get(char);
        dictionary ??= reverse(dictionaryName);
        const raw = dictionary.lookup(char);
        if (!raw) return "";
        const part = /;([^,]+)/.exec(raw)?.[1] ?? /^([^;]+)/.exec(raw)?.[1] ?? "";
        const code = part.replace(/[^a-zA-Z]/g, "").slice(0, 2).toUpperCase();
        auxCache.set(char, code);
        return code;
    }

    // The input pieces the composition's syllable boundaries cut out.
    function inputParts() {
        return context.composition.syllables
            .map((span) => context.input.slice(span.start, span.end))
            .filter((part) => part !== "");
    }

    // The engine has recomputed the composition: remember the first candidate
    // at this syllable count. It is the word the shorter lock falls back to.
    function rememberFirstCandidate() {
        if (!context.isComposing() || context.input === "") {
            historyFirst.clear();
            pressCount = 0;
            cycling = false;
            lastCandidateLength = 0;
            return;
        }
        if (!/^[a-zA-Z0-9]/.test(context.input)) return;
        if (isSpecialMode(context)) return;
        const parts = inputParts();
        const count = parts.length;
        if (count === 0) return;
        const candidate = context.composition.back?.getCandidateAt(0);
        if (!candidate?.text) return;
        const length = characters(candidate.text).length;
        if (length < lastCandidateLength) {
            for (const key of [...historyFirst.keys()]) {
                if (key > length) historyFirst.delete(key);
            }
        }
        lastCandidateLength = length;
        if (!historyFirst.has(count)) historyFirst.set(count, prefix(candidate.text, count));
    }

    context.on("update", rememberFirstCandidate);

    return {
        process(key) {
            if (key.release) return "noop";
            const input = context.input;
            if (input === "" || !/^[a-zA-Z0-9/]/.test(input)) return "noop";

            if (key.repr === "BackSpace" && cycling) {
                if (originalInput) context.setInput(originalInput);
                pressCount = 0;
                cycling = false;
                return "accepted";
            }

            if (isSpecialMode(context)) return "noop";
            if (key.repr !== trigger) {
                pressCount = 0;
                cycling = false;
                return "noop";
            }
            if (!context.isComposing()) return "noop";

            if (pressCount === 0) {
                originalInput = context.input;
                snapshotParts = inputParts();
                const candidate = context.composition.back?.getCandidateAt(0);
                snapshotCurrentFull = candidate?.text ? prefix(candidate.text, snapshotParts.length) : "";
            }
            pressCount += 1;
            cycling = true;

            const count = snapshotParts.length;
            let candidateText;
            let applyUntil;
            if (pressCount % 2 === 1) {
                candidateText = snapshotCurrentFull;
                applyUntil = count;
            } else {
                applyUntil = count - 1;
                if (applyUntil === 0) {
                    if (originalInput) context.setInput(originalInput);
                    return "accepted";
                }
                candidateText = historyFirst.get(applyUntil) ?? prefix(snapshotCurrentFull, applyUntil);
            }

            const text = characters(candidateText);
            const parts = [];
            let found = false;
            for (let i = 0; i < count; i++) {
                const syllable = snapshotParts[i].replace(/['\s]/g, "");
                const pinyin = characters(syllable).slice(0, 2).join("");
                if (i < applyUntil && i < text.length) {
                    const aux = auxCode(text[i]);
                    if (aux) {
                        parts.push(pinyin + aux);
                        found = true;
                    } else {
                        parts.push(pinyin);
                    }
                } else {
                    parts.push(pinyin);
                }
            }

            if (!found) {
                pressCount = 0;
                cycling = false;
                return "noop";
            }
            const next = parts.join("");
            if (next !== context.input) context.setInput(next);
            return "accepted";
        },
    };
}
