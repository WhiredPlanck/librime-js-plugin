// SPDX-License-Identifier: GPL-3.0-only
// Port of the qjs set's sort_by_pinyin: the comment carries the reading, so a
// candidate whose reading matches the typed code better can be moved ahead of
// its neighbours. Only the first hundred candidates are touched, and only the
// ones that carry a reading; everything else keeps its place.
//
// The reading is the bracketed part of the comment. A comment may carry
// "〖nǐ hǎo〗" or rime-frost's "［ni hao］"; the accents are removed so both
// compare the same way.

const ACCENTS = "āáǎàēéěèīíǐìōóǒòūúǔùǖǘǚǜü";
const PLAIN = "aaaaeeeeiiiioooouuuuvvvvv";
const SPACE_CODE = 0x20;
const FOLD = new Map();
for (let i = 0; i < ACCENTS.length; ++i) {
    FOLD.set(ACCENTS.charCodeAt(i), PLAIN[i]);
}

// Copies one reading out of `comment`, stripping spaces and, for the accented
// form, folding the vowels above. One pass avoids per-character arrays and
// regexp objects on the candidate hot path.
function cleanReading(comment, start, end, foldAccents) {
    let out = "";
    let chunk = start;
    for (let i = start; i < end; ++i) {
        const code = comment.charCodeAt(i);
        if (code === SPACE_CODE) {
            out += comment.slice(chunk, i);
            chunk = i + 1;
            continue;
        }
        if (foldAccents) {
            const plain = FOLD.get(code);
            if (plain !== undefined) {
                out += comment.slice(chunk, i) + plain;
                chunk = i + 1;
            }
        }
    }
    return out + comment.slice(chunk, end);
}

function readingFrom(comment) {
    let begin = comment.indexOf("〖");
    if (begin >= 0) {
        const end = comment.indexOf("〗", begin + 1);
        if (end > begin + 1) {
            return cleanReading(comment, begin + 1, end, true);
        }
    }
    begin = comment.indexOf("［");
    if (begin >= 0) {
        const end = comment.indexOf("］", begin + 1);
        if (end > begin + 1) {
            return cleanReading(comment, begin + 1, end, false);
        }
    }
    return "";
}

function weight(reading, code, userPhrase) {
    if (reading === code) return 10000 + reading.length;
    if (userPhrase && !reading) return 5000;
    if (reading.startsWith(code)) return 5000 + reading.length;
    if (reading.includes(code)) return 1000 + reading.length;
    return 0;
}

// Reorders the candidates in `slots` by weight, leaving every other slot alone.
function reorderSlots(fetched, weights, slots) {
    if (slots.length <= 1) return;
    const order = slots.slice().sort((a, b) => weights[b] - weights[a]);
    const ordered = order.map((slot) => fetched[slot]);
    for (let at = 0; at < slots.length; ++at) {
        fetched[slots[at]] = ordered[at];
    }
}

export function create({ engine }) {
    const { context } = engine;
    const LIMIT = 100;

    return {
        *filter(translation) {
            if (context.input.length <= 1) {
                yield* translation;
                return;
            }

            const input = context.input;
            const segment = context.segment;
            const start = segment ? segment.start : 0;
            const end = segment ? segment.end : input.length;
            const code = input.slice(start, end);

            const fetched = [];
            const weights = [];
            const userSlots = [];
            const withPinyinSlots = [];

            let index = 0;
            let more = false;
            for (const candidate of translation) {
                if (index >= LIMIT) {
                    more = true;
                    break;
                }
                fetched.push(candidate);
                const reading = readingFrom(candidate.comment ?? "");
                const rank = LIMIT - index;
                if (candidate.type === "user_phrase") {
                    weights.push(weight(reading, code, true) + rank);
                    userSlots.push(index);
                } else if (reading) {
                    weights.push(weight(reading, code, false) + rank);
                    withPinyinSlots.push(index);
                } else {
                    weights.push(0);
                }
                index += 1;
            }

            // Reorder each group in place, so a candidate without a reading
            // keeps the place the translator gave it.
            reorderSlots(fetched, weights, userSlots);
            reorderSlots(fetched, weights, withPinyinSlots);

            yield* fetched;
            // Continue after the part read above; a generator that returned
            // the upstream iterator instead would drop the rest of the menu.
            if (more) yield* translation;
        },
    };
}
