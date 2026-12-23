// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's v_filter: in a two-letter v-mode code, one-character
// candidates come before longer words.

const SPECIAL = new Set([
    "0️⃣", "1️⃣", "2️⃣", "3️⃣", "4️⃣", "5️⃣", "6️⃣", "7️⃣", "8️⃣", "9️⃣", "Vs.",
]);

export function create({ engine }) {
    return {
        *filter(translation) {
            const code = engine.context.input;
            if (!(code.length === 2 && code.startsWith("v"))) {
                yield* translation;
                return;
            }
            const held = [];
            for (const candidate of translation) {
                if (SPECIAL.has(candidate.text) ||
                    Array.from(candidate.text).length === 1) {
                    yield candidate;
                } else {
                    held.push(candidate);
                }
            }
            for (const candidate of held) yield candidate;
        },
    };
}