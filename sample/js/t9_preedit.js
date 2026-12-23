// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's t9_preedit. In a nine-key schema the input line is digits,
// so the preedit should show what the candidate actually reads as: its text for
// a word, its comment for punctuation.

export function create() {
    return {
        *filter(translation) {
            for (const candidate of translation) {
                const preedit = /[0-9A-Za-z]/.test(candidate.text)
                    ? candidate.text
                    : candidate.comment;
                yield candidate.with({ preedit });
            }
        },
    };
}
