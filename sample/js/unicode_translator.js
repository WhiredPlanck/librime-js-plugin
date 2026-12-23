// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's unicode translator: "U62fc" gives 拼.
//
// The segment must carry the "unicode" tag, which a recognizer pattern adds:
//
//   recognizer/patterns/unicode: "^U[a-fA-F0-9]+$"
//
// The trigger is the pattern's second character, so a schema can move it from
// U to something else without touching this file.

export function create({ engine }) {
    const config = engine.schema.config;
    const pattern = config.getString("recognizer/patterns/unicode") ?? "UU";
    const trigger = pattern.charAt(1) || "U";
    const MAX_CODE_POINT = 0x10ffff;

    return {
        *translate(input, segment) {
            if (!segment.tags.includes("unicode") || !input.startsWith(trigger)) {
                return;
            }
            const digits = input.slice(trigger.length);
            if (!/^[0-9A-Fa-f]+$/.test(digits)) {
                return;
            }
            const code = Number.parseInt(digits, 16);
            if (code > MAX_CODE_POINT) {
                yield { text: "数值超限！", comment: `U${digits}` };
                return;
            }
            yield {
                text: String.fromCodePoint(code),
                comment: `U${code.toString(16)}`,
            };
            // Also offer the sixteen code points that extend the typed code by
            // one more hex digit, so "U62f" can be narrowed down by picking
            // from the list instead of typing the last digit.
            if (code < 0x10000) {
                for (let offset = 0; offset < 16; ++offset) {
                    yield {
                        text: String.fromCodePoint(code * 16 + offset),
                        comment: `U${code.toString(16)}~${offset.toString(16)}`,
                    };
                }
            }
        },
    };
}
