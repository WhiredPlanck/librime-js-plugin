// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's en_spacer: after an English word, a following English
// candidate starts with a space, so two words do not run together.

function latest(engine) {
    const history = engine.context.commitHistory;
    return history.length ? history[history.length - 1].text : "";
}

export function create({ engine }) {
    return {
        *filter(translation) {
            const previous = latest(engine);
            for (const candidate of translation) {
                if (/^[A-Za-z']+$/.test(candidate.text) &&
                    /^ ?[A-Za-z']+$/.test(previous)) {
                    yield candidate.with({
                        text: candidate.text.replace(/([A-Za-z]+'?[A-Za-z]*)/g, " $1"),
                    });
                } else {
                    yield candidate;
                }
            }
        },
    };
}