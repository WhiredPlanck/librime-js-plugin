// Port of rime-ice's pin_cand_filter: while a candidate's code matches a list
// from the schema, that candidate is moved to the front of the menu.
//
//   pin_cand_filter:
//     - "l\t了 啦"
//     - "ni hao\t你好"
//
// The left side is the candidate's preedit without spaces, the right side the
// texts to order. A code written with spaces also matches its short forms:
// "ni hao" matches "nih", and "zhi chi" matches "zhic" and "zhich" as well,
// unless a short form is listed on its own line, which wins.

export function create({ engine, name }) {
    const config = engine.schema.config;
    const entries = config.get(name) ?? [];
    const codes = new Map();

    const parse = (entry) => {
        if (typeof entry !== "string") return null;
        const tab = entry.indexOf("\t");
        if (tab <= 0) return null;
        const preedit = entry.slice(0, tab);
        const texts = entry
            .slice(tab + 1)
            .split(/\s*>\s*|\s+/)
            .filter(Boolean);
        return preedit && texts.length ? { preedit, texts } : null;
    };

    const parsed = entries.map(parse).filter(Boolean);
    for (const { preedit, texts } of parsed) {
        codes.set(preedit.replace(/ /g, ""), texts);
    }
    // A short form is generated only when no line spells it out itself.
    for (const { preedit, texts } of parsed) {
        const space = preedit.lastIndexOf(" ");
        if (space < 0) continue;
        const head = preedit.slice(0, space).replace(/ /g, "");
        const tail = preedit.slice(space + 1);
        const shorts = [head + tail[0]];
        if (/^[zcs]h/.test(tail)) shorts.push(head + tail.slice(0, 2));
        for (const code of shorts) {
            if (!codes.has(code)) codes.set(code, texts);
        }
    }

    return {
        /**
         * Only candidates whose code is in the list are moved; once the menu
         * leaves those codes, everything that was held back comes out in its
         * original order.
         */
        *filter(translation) {
            if (codes.size === 0) {
                yield* translation;
                return;
            }
            // The whole typed code, which a candidate for the full input has
            // as its own code. Such a candidate is the best one for the input
            // as it stands and comes out before anything held back.
            const typed = engine.context.getPreedit().text
                                .replace(/[^A-Za-z]/g, "");

            const promoted = [];
            const others = [];
            let found = 0;

            for (const candidate of translation) {
                const code = candidate.preedit.replace(/ /g, "");
                const texts = codes.get(code);
                if (!texts) {
                    // The menu has moved past the pinned codes, so what was
                    // read ahead is all there is for them.
                    if (code === typed) {
                        yield candidate;
                    } else {
                        others.push(candidate);
                    }
                    break;
                }
                const index = texts.indexOf(candidate.text);
                if (index < 0) {
                    others.push(candidate);
                } else {
                    promoted[index] = candidate;
                    found += 1;
                }
                if (found === texts.length || others.length > 100) break;
            }

            for (const candidate of promoted) {
                if (candidate) yield candidate;
            }
            for (const candidate of others) yield candidate;
            // Reading on continues after the candidates consumed above.
            yield* translation;
        },
    };
}
