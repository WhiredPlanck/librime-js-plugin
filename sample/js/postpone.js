// SPDX-License-Identifier: GPL-3.0-only
// Port of sbsrf's postpone filter: remembers which candidate was preferred at
// each shorter code length, and pushes those words back when the input grows,
// so a longer code is not spent on a word already offered earlier.
//
// The remembered table belongs to the schema, not to one call, so it lives in
// the factory closure. Entries at or above the current length are dropped:
// they were preferences of a longer code, which says nothing about this one.

export function create({ engine }) {
    const { context } = engine;
    const known = new Map();
    const characters = (text) => Array.from(text).length;

    // Only offer to postpone when the caret is at the end, i.e. not while
    // backtracking into an earlier segment, and when the schema asked for it.
    function tagsMatch() {
        if (context.caretPos !== context.input.length) return false;
        return context.getOption("postpone");
    }

    return {
        tagsMatch,

        *filter(translation) {
            const segment = context.segment;
            const input = segment
                ? context.input.slice(segment.start, segment.end)
                : "";
            const stroke = context.getProperty("stroke_input") ?? "";
            const length = characters(input) + characters(stroke);

            for (const [text, seen] of known) {
                if (seen >= length) known.delete(text);
            }

            const postponed = [];
            const held = [];
            let first = true;
            let count = 0;
            let wordLength = 0;

            for (const candidate of translation) {
                const text = candidate.text;
                if (wordLength === 0) wordLength = characters(text);

                // Hint candidates are fixed advice, not lookup results.
                if (candidate.type === "hint") {
                    yield candidate;
                    continue;
                }

                // Once candidates get shorter than the preferred word, every
                // postponed word sort after the words of that length, in the
                // order they were preferred: longest first.
                if (characters(text) < wordLength || count >= 10) {
                    yield* postponed.sort(
                        (a, b) => known.get(b.text) - known.get(a.text));
                    postponed.length = 0;
                    yield* held;
                    held.length = 0;
                    yield candidate;
                    continue;
                }

                // A word already preferred for a shorter input goes back.
                if ((known.get(text) ?? Infinity) < length) {
                    postponed.push(candidate);
                    continue;
                }

                if (first && characters(text) <= 4) {
                    known.set(text, length);
                    first = false;
                    yield candidate;
                } else if (candidate.type === "fixed") {
                    yield candidate;
                } else {
                    held.push(candidate);
                }
                count += 1;
            }

            yield* postponed.sort(
                (a, b) => known.get(b.text) - known.get(a.text));
            yield* held;
        },
    };
}
