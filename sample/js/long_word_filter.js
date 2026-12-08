// Port of rime-ice's long_word_filter: holds short candidates back for a few
// places so a longer word can rise above its single-character readings.
//
// Not everything may be promoted: the first candidate sets the length to beat,
// and anything containing a letter or digit is left alone, because promoting
// "abc" over "阿" would make the menu harder to read rather than easier.
//
// The two numbers come from this component's section in the schema:
//
//   long_word_filter:
//     count: 2   # how many words to promote
//     idx: 4     # leave the first idx-1 candidates in place

export function create({ engine, name }) {
    const config = engine.schema.config;
    const count = config.getInt(`${name}/count`) ?? 2;
    const index = config.getInt(`${name}/idx`) ?? 4;

    // Count code points, not UTF-16 units, so a surrogate pair is one character.
    const length = (text) => Array.from(text).length;
    const hasLetterOrDigit = (text) => /[0-9A-Za-z]/.test(text);

    return {
        *filter(translation) {
            const held = [];
            let firstLength = 0;
            let seen = 0;
            let promoted = 0;
            let done = false;

            for (const candidate of translation) {
                seen += 1;
                if (done) {
                    // Still draining a single pass: the translation cannot be
                    // read twice, so nothing may be skipped over.
                    yield candidate;
                    continue;
                }
                const size = length(candidate.text);
                if (firstLength === 0) {
                    firstLength = size;
                }
                if (seen < index || size <= firstLength ||
                    hasLetterOrDigit(candidate.text)) {
                    held.push(candidate);
                } else {
                    yield candidate;
                    promoted += 1;
                }
                if (promoted >= count || held.length > 50) {
                    done = true;
                }
            }
            // The held candidates follow the promoted ones, in their original
            // order and without being rebuilt.
            for (const candidate of held) {
                yield candidate;
            }
        },
    };
}
