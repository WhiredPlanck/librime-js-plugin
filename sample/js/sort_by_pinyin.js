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
const FOLD = new Map(Array.from(ACCENTS, (char, index) => [char, PLAIN[index]]));

function unaccent(text) {
    return Array.from(text, (char) => FOLD.get(char) ?? char).join("");
}

function readingFrom(comment) {
    let match = /〖(.+?)〗/.exec(comment);
    if (match) return unaccent(match[1]).replace(/ /g, "");
    match = /［(.*?)］/.exec(comment);
    return match ? match[1].replace(/ /g, "") : "";
}

function weight(reading, code, userPhrase) {
    if (reading === code) return 10000 + reading.length;
    if (userPhrase && !reading) return 5000;
    if (reading.startsWith(code)) return 5000 + reading.length;
    if (reading.includes(code)) return 1000 + reading.length;
    return 0;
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
            const userPhrases = [];
            const withPinyin = [];

            let index = 0;
            for (const candidate of translation) {
                if (index >= LIMIT) break;
                fetched.push(candidate);
                const reading = readingFrom(candidate.comment ?? "");
                const rank = LIMIT - index;
                if (candidate.type === "user_phrase") {
                    userPhrases.push({
                        index,
                        candidate,
                        weight: weight(reading, code, true) + rank,
                    });
                } else if (reading) {
                    withPinyin.push({
                        index,
                        candidate,
                        weight: weight(reading, code, false) + rank,
                    });
                }
                index += 1;
            }

            // Reorder each group in place, so a candidate without a reading
            // keeps the place the translator gave it. Remember the original
            // slots before sorting the group itself.
            const userSlots = userPhrases.map((item) => item.index);
            userPhrases.sort((a, b) => b.weight - a.weight);
            userSlots.forEach((slot, at) => {
                fetched[slot] = userPhrases[at].candidate;
            });
            const pinyinSlots = withPinyin.map((item) => item.index);
            withPinyin.sort((a, b) => b.weight - a.weight);
            pinyinSlots.forEach((slot, at) => {
                fetched[slot] = withPinyin[at].candidate;
            });

            yield* fetched;
            // Continue after the part read above; a generator that returned
            // the upstream iterator instead would drop the rest of the menu.
            yield* translation;
        },
    };
}
