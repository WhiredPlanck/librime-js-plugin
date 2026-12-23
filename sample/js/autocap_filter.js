// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's autocap_filter. English dictionaries keep their words in
// lower case, so the case of what the user typed decides the case of the
// candidate: "hello" stays, "Hello" is titled, "HEllo" is shouted. A candidate
// is left alone when it contains anything but ASCII, contains a space, merely
// repeats the input, or is a word that does not match the code at all.

export function create({ engine }) {
    const { context } = engine;

    const lettersAndPunctuation = (text) =>
        text.replace(/[\s\p{P}]/gu, "");
    const plain = (text) => /^[\x20-\x7e]*$/.test(text) && !/\s/.test(text);

    return {
        *filter(translation) {
            const code = context.input;
            let shout = false;
            let title = false;
            // One letter, or an input that starts lower case or with
            // punctuation, says nothing about case.
            if (code.length > 1 && /^[A-Z]/.test(code)) {
                shout = /^[A-Z][A-Z]/.test(code);
                title = !shout;
            }

            const pure = lettersAndPunctuation(code);
            for (const candidate of translation) {
                const text = candidate.text;
                const pureText = lettersAndPunctuation(text);
                const matchesCode = pure.toLowerCase() === pureText.toLowerCase();
                if (!plain(text) ||
                    pureText.startsWith(code) ||
                    (candidate.type !== "completion" && !matchesCode)) {
                    yield candidate;
                } else if (shout) {
                    yield candidate.with({ text: text.toUpperCase() });
                } else if (title) {
                    yield candidate.with({
                        text: text.replace(/^[a-z]/, (c) => c.toUpperCase()),
                    });
                } else {
                    yield candidate;
                }
            }
        },
    };
}
