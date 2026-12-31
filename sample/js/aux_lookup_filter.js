// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-frost's current aux_lookup_filter: a character's Moqi auxiliary
// code comes from `char=code` data. A candidate survives when one of its
// characters has a code starting with the typed auxiliary code; a two-letter
// code may also match a subsequence across characters.
//
// The original loads `lua/aux_code/moqi_aux_code.txt` (40,502 `char=code` rows,
// about 298 KiB) into a Lua table. This port reads the same text lazily on the
// first auxiliary lookup, then keeps a sorted code-point index in typed arrays
// plus one packed string, so a normal composition never loads it and the
// loaded table stays small on the JavaScript heap.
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

const SEPARATOR = "\u0000";
const MAX_AUX_LENGTH = 2;
const AUX_DELIMITERS = [",", "'"];
const EMPTY_TABLE = {
    keys: new Int32Array(0),
    offsets: new Uint32Array(1),
    values: "",
};

function codePoints(text) {
    const points = [];
    for (let i = 0; i < text.length; ) {
        const cp = text.codePointAt(i);
        points.push(cp);
        i += cp > 0xffff ? 2 : 1;
    }
    return points;
}

function auxFromTail(tail) {
    let end = Math.min(tail.length, MAX_AUX_LENGTH);
    for (const delimiter of AUX_DELIMITERS) {
        const index = tail.indexOf(delimiter);
        if (index >= 0 && index < end) end = index;
    }
    return tail.slice(0, end);
}

function readCodes(file) {
    const text =
        std.loadFile(userDataDir + file) ?? std.loadFile(sharedDataDir + file);
    if (text === null) return EMPTY_TABLE;

    const keys = [];
    const codes = [];
    let start = 0;
    while (start < text.length) {
        let end = text.indexOf("\n", start);
        if (end < 0) end = text.length;
        let stop = end;
        if (stop > start && text.charCodeAt(stop - 1) === 13) stop -= 1;
        const at = text.indexOf("=", start);
        if (at > start && at < stop) {
            const code = text.slice(at + 1, stop);
            if (code) {
                keys.push(text.codePointAt(start));
                codes.push(code);
            }
        }
        start = end + 1;
    }

    const order = [];
    for (let i = 0; i < keys.length; ++i) order.push(i);
    order.sort((a, b) => keys[a] - keys[b]);

    const sorted = new Int32Array(order.length);
    const offsets = new Uint32Array(order.length + 1);
    let values = "";
    for (let i = 0; i < order.length; ++i) {
        const index = order[i];
        sorted[i] = keys[index];
        offsets[i] = values.length;
        values += codes[index] + SEPARATOR;
    }
    offsets[order.length] = values.length;
    return { keys: sorted, offsets, values };
}

function lowerBound(keys, key) {
    let lo = 0;
    let hi = keys.length;
    while (lo < hi) {
        const mid = (lo + hi) >> 1;
        if (keys[mid] < key) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

function codesOf(table, key) {
    let index = lowerBound(table.keys, key);
    if (index === table.keys.length || table.keys[index] !== key) return "";
    let codes = table.values.slice(
        table.offsets[index],
        table.offsets[index + 1] - 1,
    );
    let next = index + 1;
    while (next < table.keys.length && table.keys[next] === key) {
        codes +=
            SEPARATOR +
            table.values.slice(table.offsets[next], table.offsets[next + 1] - 1);
        next += 1;
    }
    return codes;
}

function charMatches(codes, aux) {
    let start = 0;
    while (start <= codes.length) {
        const end = codes.indexOf(SEPARATOR, start);
        const stop = end < 0 ? codes.length : end;
        if (codes.startsWith(aux, start)) return true;
        if (end < 0) return false;
        start = end + 1;
    }
    return false;
}

function matchesSubsequence(sequences, aux) {
    let at = 0;
    for (const codes of sequences) {
        if (at >= aux.length) return true;
        if (charMatches(codes, aux[at])) at += 1;
    }
    return at >= aux.length;
}

function candidateMatches(codes, aux) {
    for (let i = 0; i < codes.length; ++i) {
        if (charMatches(codes[i], aux)) return true;
    }
    return aux.length > 1 && matchesSubsequence(codes, aux);
}

function variantPositions(group) {
    let width = 0;
    for (const item of group) width = Math.max(width, item.points.length);
    const positions = [];
    for (let pos = 0; pos < width; pos += 1) {
        let first;
        let differs = false;
        for (const item of group) {
            const point = item.points[pos];
            if (point === undefined) continue;
            if (first === undefined) first = point;
            else if (point !== first) {
                differs = true;
                break;
            }
        }
        if (differs) positions.push(pos);
    }
    return positions;
}

function variantGroup(items) {
    if (items.length < 2) return null;
    const groups = new Map();
    for (const item of items) {
        const width = item.points.length;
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
    for (const position of positions) {
        const characterCodes = item.codes[position];
        if (characterCodes !== undefined && charMatches(characterCodes, aux)) {
            return true;
        }
    }
    if (aux.length <= 1) return false;
    let at = 0;
    for (const position of positions) {
        if (at >= aux.length) return true;
        const characterCodes = item.codes[position];
        if (characterCodes !== undefined &&
            charMatches(characterCodes, aux[at])) {
            at += 1;
        }
    }
    return at >= aux.length;
}

export function create({ engine, namespace }) {
    const { context, schema } = engine;
    const file = schema.config.getString(namespace + "/file") ?? "/lua/aux_code/moqi_aux_code.txt";
    const trigger = schema.config.getString("frost_aux_filter/trigger_key") ?? "`";
    let codes = null;

    function tableCodes() {
        if (codes === null) codes = readCodes(file);
        return codes;
    }

    return {
        *filter(translation) {
            const input = context.input;
            const triggerAt = input.indexOf(trigger);
            if (triggerAt < 0) {
                yield* translation;
                return;
            }

            const tail = input.slice(triggerAt + trigger.length);
            const aux = auxFromTail(tail);
            if (!aux) {
                yield* translation;
                return;
            }

            const table = tableCodes();
            const items = [];
            for (const candidate of translation) {
                const points = codePoints(candidate.text);
                const candidateCodes = [];
                for (let i = 0; i < points.length; ++i) {
                    candidateCodes.push(codesOf(table, points[i]));
                }
                items.push({ candidate, points, codes: candidateCodes });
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