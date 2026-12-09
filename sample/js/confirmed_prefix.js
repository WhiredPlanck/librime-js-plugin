// Keeps a composition that is about to be committed re-editable, and finds
// where its confirmed prefix ends.
//
// rime marks a segment `confirmed` once the user has accepted it as part of a
// longer sentence, and from then on it is no longer offered to the memory when
// the sentence is committed, so a sentence built in pieces is not learned. It
// also cannot be gone back over. Putting those segments back to `selected`
// before the commit keeps them editable, which is what sbsrf's editors do
// (rime/home#276).
//
// The sample is the two parts that are general:
//
//   - `confirmedPrefix(context)`: the end of the last accepted segment, which
//     rime does not expose as a getter. Anything scheme-specific starts here.
//   - the handler: on a key that would finish the composition, step every
//     `confirmed` segment back to `selected` and let the key carry on.
//
// A schema can gate it on one of its own switches, as sbsrf does:
//
//   confirmed_prefix:
//     option: back_insert      # act only while this option is on
//     digits: true             # treat a digit as a commit key too
//
// The pinyin side of sbsrf's editor — appending the last syllable's extra
// codes to the first one, and walking the caret back over them — is arithmetic
// over `context.input` and the confirmed prefix below; it stays in the scheme.

const COMMIT_KEYS = ["space", "Return"];

// The length of the input the user has already accepted. A segment counts once
// it is `selected` (chosen but still editable) or `confirmed` (taken as part of
// the sentence), and the prefix is the end of the last one.
export function confirmedPrefix(context) {
    const accepted = (status) => status === "selected" || status === "confirmed";
    let prefix = 0;
    for (const segment of context.segments) {
        if (accepted(segment.status)) {
            prefix = segment.end;
        }
    }
    return prefix;
}

export function create({ engine }) {
    const { context, schema } = engine;
    const config = schema.config;
    const option = config.getString("confirmed_prefix/option");
    const digits = config.getBool("confirmed_prefix/digits") ?? false;
    const keys = new Set(COMMIT_KEYS);

    function finishing(key) {
        if (key.release) return false;
        if (keys.has(key.repr)) return true;
        return digits && /^[0-9]$/.test(key.repr);
    }

    return {
        process(key) {
            if (!finishing(key)) return "noop";
            if (option && !context.getOption(option)) return "noop";
            if (confirmedPrefix(context) === 0) return "noop";

            // A confirmed segment is one rime will neither learn nor reopen, so
            // step it back. The key is not consumed: the editor after this
            // processor still has to do the committing.
            for (const segment of context.segments) {
                if (segment.status === "confirmed") {
                    segment.setStatus("selected");
                }
            }
            return "noop";
        },
    };
}
