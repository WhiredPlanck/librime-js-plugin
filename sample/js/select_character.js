// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's select_character. Two keys, normally the brackets, take
// one character out of the selected candidate: the first or the last. What is
// left of the composition stays in the input, so taking a character from the
// middle of a sentence does not throw away the rest of it.

export function create({ engine }) {
    const config = engine.schema.config;
    const first = config.getString("key_binder/select_first_character");
    const last = config.getString("key_binder/select_last_character");

    return {
        process(key) {
            const { context } = engine;
            if (key.release || !context.hasMenu() || (!first && !last)) {
                return "noop";
            }
            const candidate = context.getSelectedCandidate();
            if (!candidate) return "noop";

            const characters = Array.from(candidate.text);
            let character;
            if (key.repr === first) {
                character = characters[0];
            } else if (key.repr === last) {
                character = characters[characters.length - 1];
            } else {
                return "noop";
            }
            if (!character) return "noop";

            // The candidate may appear anywhere in the text that would be
            // committed, so find it by plain text, not by pattern.
            const commit = context.getCommitText();
            const start = commit.indexOf(candidate.text);
            if (start < 0) return "noop";

            // Read the caret and the input before clearing them.
            const caret = context.caretPos;
            const input = context.input;
            const head = commit.slice(0, start) + character;
            let tail = commit.slice(start + candidate.text.length);

            engine.commitText(head);
            context.clear();
            if (caret !== input.length) tail += input.slice(caret);
            if (tail) context.pushInput(tail);
            return "accepted";
        },
    };
}
