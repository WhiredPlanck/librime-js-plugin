// SPDX-License-Identifier: GPL-3.0-only
// Port of Wanxiang's partial_commit: Ctrl+digit commits the first N characters
// of the selection and keeps the rest of the input, so the user can carry on
// from where the accepted part ended. It is the counterpart to a full commit
// when the first characters are already right but the rest is still being
// typed.
//
// The cut is rime's own syllable boundary. `composition.syllables` is the list
// of half-open ranges rime builds for caret movement; the Nth character ends at
// the end of the Nth range that starts at or after the current segment. The
// digit names characters, not bytes, so the count is clamped by the candidate's
// length as well.
//
// The original also maps `[` and `]` to the first and last character of the
// candidate. That is `sample/js/select_character.js` here, so this file keeps
// only the Ctrl+digit half.
//
// Schema:
//   partial_commit:
//     control_digits: true

const DIGITS = new Map([
    [0x31, 1], [0x32, 2], [0x33, 3], [0x34, 4], [0x35, 5],
    [0x36, 6], [0x37, 7], [0x38, 8], [0x39, 9], [0x30, 10],
    [0xffb1, 1], [0xffb2, 2], [0xffb3, 3], [0xffb4, 4], [0xffb5, 5],
    [0xffb6, 6], [0xffb7, 7], [0xffb8, 8], [0xffb9, 9], [0xffb0, 10],
]);

// The text of the accepted segments, and the start of the segment still being
// edited. The accepted text is not `confirmedPos`: it can be shorter than the
// input that produced it.
function acceptedText(context) {
    const segments = context.segments;
    if (segments.length === 0) return { text: "", base: 0 };
    const input = context.input;
    let text = "";
    for (let i = 0; i < segments.length - 1; i++) {
        const segment = segments[i];
        const candidate = segment.selectedCandidate;
        if (candidate) {
            text += candidate.text;
        } else if (!segment.hasTag("phony")) {
            text += input.slice(segment.start, segment.end);
        }
    }
    return { text, base: segments[segments.length - 1].start };
}

// The vertices at or after the current segment, as JavaScript indices.
function stopsFor(context, base) {
    const spans = context.composition.syllables;
    if (spans.length === 0) return [];
    const stops = [spans[0].start];
    for (const span of spans) stops.push(span.end);
    return stops.filter((stop) => stop >= base);
}

export function create({ engine }) {
    const { context, schema } = engine;
    const enabled =
        schema.config.getBool("partial_commit/control_digits") ?? true;

    return {
        process(key) {
            if (!enabled || key.release || !key.ctrl) return "noop";
            const count = DIGITS.get(key.keycode);
            if (!count || !context.isComposing()) return "noop";

            const candidate =
                context.getSelectedCandidate() ??
                context.segment?.getCandidateAt(0);
            if (!candidate || !candidate.text) return "noop";

            const { text: accepted, base } = acceptedText(context);
            const stops = stopsFor(context, base);
            const characters = Array.from(candidate.text);
            const n = Math.min(count, stops.length - 1, characters.length);
            if (n <= 0) return "noop";

            const head = characters.slice(0, n).join("");
            let rest = context.input.slice(stops[n]);
            if (rest.startsWith("'") || rest.startsWith(" ")) {
                rest = rest.slice(1);
            }

            engine.commitText(accepted + head);
            context.clear();
            if (rest) context.pushInput(rest);
            return "accepted";
        },
    };
}
