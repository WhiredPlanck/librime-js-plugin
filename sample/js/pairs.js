// SPDX-License-Identifier: GPL-3.0-only
// Port of the qjs set's pairs: a symbol picked from the menu is committed
// together with its closing partner, and on macOS the system caret is moved
// back between them so the next character lands inside the pair.
//
// The cursor move is outside rime: it runs an AppleScript with the `os` module,
// which the trust model allows. Other platforms only commit the pair, so the
// caret stays after it.

import * as os from "os";

const PAIRS = {
    "`": "`",
    '"': '"',
    "“": "”",
    "'": "'",
    "‘": "’",
    "(": ")",
    "（": "）",
    "「": "」",
    "[": "]",
    "【": "】",
    "〔": "〕",
    "［": "］",
    "〚": "〛",
    "〘": "〙",
    "{": "}",
    "『": "』",
    "〖": "〗",
    "｛": "｝",
    "《": "》",
};

const MOVE_LEFT = 'osascript -e \'tell application "System Events" to tell front process to key code 123\'';

function moveCursorLeft() {
    try {
        os.exec(["/bin/sh", "-c", MOVE_LEFT], { block: false });
    } catch (error) {
        console.error("pairs: cannot move the cursor: " + error);
    }
}

// The index a key selects: space or Return take the first candidate, 1-9 the
// numbered one, and 0 the tenth. Anything else is not a selection.
function pickedIndex(repr) {
    if (repr === "space" || repr === "Return") return 0;
    if (/^[1-9]$/.test(repr)) return Number(repr) - 1;
    if (repr === "0") return 9;
    return -1;
}

export function create({ engine }) {
    const { context } = engine;

    return {
        process(key) {
            if (key.release || !context.hasMenu()) return "noop";
            const segment = context.segment;
            if (!segment) return "noop";

            const index = pickedIndex(key.repr);
            if (index < 0) return "noop";
            const candidate = segment.getCandidateAt(index);
            if (!candidate) return "noop";

            const close = Object.hasOwn(PAIRS, candidate.text)
                ? PAIRS[candidate.text]
                : undefined;
            if (!close) return "noop";

            engine.commitText(candidate.text + close);
            context.clear();
            if (os.platform === "darwin") moveCursorLeft();
            return "accepted";
        },
    };
}
