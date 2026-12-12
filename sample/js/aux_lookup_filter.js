// Port of rime-frost's current aux_lookup_filter: a character's Moqi auxiliary
// code comes from `char=code` data. A candidate survives when one of its
// characters has a code starting with the typed auxiliary code; a two-letter
// code may also match a subsequence across characters.
//
// The original loads `lua/aux_code/moqi_aux_code.txt` (40,502 `char=code` rows,
// about 298 KiB) into a Lua table. This port reads the same text lazily on the
// first auxiliary lookup, so a normal composition never loads it.
//
// The original also registers a `char_processor` for the character-by-character
// mode and strips the trigger when a candidate is selected; this sample ports
// only the filter, which covers phrases and sentences.
//
// The file comes from `aux_lookup_filter/file`, relative to the user data
// directory and then the shared one (default
// `/lua/aux_code/moqi_aux_code.txt`). The trigger comes from
// `frost_aux_filter/trigger_key` (default "`").

import * as std from "std";
import { sharedDataDir, userDataDir } from "rime";

function splitChars(text) {
    return Array.from(text);
}

function readCodes(file) {
    const codes = new Map();
    const text =
        std.loadFile(userDataDir + file) ?? std.loadFile(sharedDataDir + file);
    if (text === null) return codes;
    for (const line of text.split("\n")) {
        const at = line.indexOf("=");
        if (at <= 0) continue;
        const char = line.slice(0, at);
        const code = line.slice(at + 1);
        if (!code) continue;
        const existing = codes.get(char);
        if (existing === undefined) codes.set(char, [code]);
        else existing.push(code);
    }
    return codes;
}

function codesOf(codes, char) {
    return codes.get(char) ?? [];
}

function charMatches(characterCodes, aux) {
    return characterCodes.some((code) => code.startsWith(aux));
}

function matchesSubsequence(sequences, aux) {
    let at = 0;
    for (const characterCodes of sequences) {
        if (at >= aux.length) return true;
        if (characterCodes.some((code) => code.startsWith(aux[at]))) at += 1;
    }
    return at >= aux.length;
}

function candidateMatches(codes, aux) {
    if (codes.some((items) => charMatches(items, aux))) return true;
    return aux.length > 1 && matchesSubsequence(codes, aux);
}

function variantPositions(group) {
    let width = 0;
    for (const item of group) width = Math.max(width, item.chars.length);
    const positions = [];
    for (let pos = 0; pos < width; pos += 1) {
        let first;
        let differs = false;
        for (const item of group) {
            const char = item.chars[pos];
            if (char === undefined) continue;
            if (first === undefined) first = char;
            else if (char !== first) {
                differs = true;
                break;
            }
        }
        if (differs) positions.push(pos);
    }
    return positions;
}

function variantGroup(items) {
    const groups = new Map();
    for (const item of items) {
        const width = item.chars.length;
        if (!groups.has(width)) groups.set(width, []);
        groups.get(width).push(item);
    }
    for (const group of groups.values()) {
        if (group.length < 2) continue;
        const positions = variantPositions(group);
        if (positions.length > 0) return { group, positions };
    }
    return null;
}

function matchesPositions(item, aux, positions) {
    const selected = positions
        .map((pos) => item.codes[pos])
        .filter((characterCodes) => characterCodes !== undefined);
    if (selected.some((characterCodes) => charMatches(characterCodes, aux))) {
        return true;
    }
    return aux.length > 1 && matchesSubsequence(selected, aux);
}

export function create({ engine, name }) {
    const { context, schema } = engine;
    const file = schema.config.getString(name + "/file") ?? "/lua/aux_code/moqi_aux_code.txt";
    const trigger = schema.config.getString("frost_aux_filter/trigger_key") ?? "`";
    let codes = null;

    function tableCodes() {
        if (codes === null) codes = readCodes(file);
        return codes;
    }

    return {
        *filter(translation) {
            const input = context.input;
            const at = input.indexOf(trigger);
            if (at < 0) {
                yield* translation;
                return;
            }

            const tail = input.slice(at + trigger.length);
            const aux = (tail.split(/[,']/, 1)[0] ?? "").slice(0, 2);
            if (!aux) {
                yield* translation;
                return;
            }

            const table = tableCodes();
            const items = [];
            for (const candidate of translation) {
                const chars = splitChars(candidate.text);
                items.push({
                    candidate,
                    chars,
                    codes: chars.map((char) => codesOf(table, char)),
                });
            }

            const variant = variantGroup(items);
            const matched = [];
            if (variant) {
                for (const item of variant.group) {
                    if (matchesPositions(item, aux, variant.positions)) {
                        matched.push(item.candidate);
                    }
                }
            }
            if (matched.length === 0) {
                for (const item of items) {
                    if (candidateMatches(item.codes, aux)) {
                        matched.push(item.candidate);
                    }
                }
            }

            // The original narrows the menu to the matches; when nothing
            // matches it yields nothing, and the user backs up or types on.
            yield* matched;
        },
    };
}