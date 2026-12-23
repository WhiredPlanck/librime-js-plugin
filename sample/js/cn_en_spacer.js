// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's cn_en_spacer: a candidate that mixes Chinese and ASCII
// gets a space at each seam, so "VIP中P" reads as "VIP 中 P".

function addSpaces(text) {
    return text
        .replace(/([\u3400-\u9fff])([A-Za-z0-9])/g, "$1 $2")
        .replace(/([A-Za-z0-9])([\u3400-\u9fff])/g, "$1 $2");
}

export function create() {
    return {
        *filter(translation) {
            for (const candidate of translation) {
                const text = candidate.text;
                if (/[\u3400-\u9fff]/.test(text) && /[A-Za-z0-9]/.test(text)) {
                    yield candidate.with({ text: addSpaces(text) });
                } else {
                    yield candidate;
                }
            }
        },
    };
}