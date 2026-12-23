// SPDX-License-Identifier: GPL-3.0-only
// Port of the single-letter part of Wanxiang's super_english translator.
//
// When the user types one ASCII letter, both cases are offered: the one typed
// first, the other one just behind it. That is how "w" can still produce "W"
// without holding Shift. The original derives this from the input alone, so it
// ports as is; its dictionary lookup and formatting are left out.
//
// Gate it on an option the schema turns on for English input, the way the
// original is gated on "english" and refuses ascii_mode. In ascii mode the
// letter is going straight to the application, so there is nothing to offer.

export function create({ engine }) {
    const { context } = engine;

    const isLetter = (text) => /^[A-Za-z]$/.test(text);

    return {
        *translate(input, segment) {
            if (!isLetter(input)) return;
            if (context.getOption("ascii_mode")) return;
            if (!context.getOption("english")) return;

            const typed = input;
            const other = typed === typed.toUpperCase()
                ? typed.toLowerCase()
                : typed.toUpperCase();

            // The typed case sorts above the other one. Both are completion
            // candidates, as in the original, so a later filter can tell them
            // from dictionary words.
            yield {
                text: typed,
                type: "completion",
                preedit: input,
                quality: 1.602,
            };
            yield {
                text: other,
                type: "completion",
                preedit: input,
                quality: 1.601,
            };
        },
    };
}
