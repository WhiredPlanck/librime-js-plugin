// SPDX-License-Identifier: GPL-3.0-only
// Port of sbsrf's radical filter: while the segment carries a reverse lookup
// tag, every candidate gets its radical appended, and a fly-code comment has
// the code itself and its repeats removed first.
//
// The table comes from `<user data>/lua/sbxlm/radicals.txt`, one
// "character<TAB>radical" pair per line; schema sbxm uses sbxmcf.txt instead.

import * as std from "std";
import { userDataDir } from "rime";

function loadRadicals(directory, file) {
    const radicals = new Map();
    const text = std.loadFile(directory + file);
    if (text === null) return radicals;
    for (const line of text.split("\n")) {
        const fields = /^([^\t]+)\t([^\t]+)/.exec(line);
        if (fields) radicals.set(fields[1], fields[2]);
    }
    return radicals;
}

// Drops the input itself and repeated codes from a space-separated comment.
function cleanComment(comment, input) {
    const seen = new Set();
    const tokens = [];
    for (const token of comment.split(/\s+/)) {
        if (!token || token === input || seen.has(token)) continue;
        seen.add(token);
        tokens.push(token);
    }
    return tokens.join(" ");
}

export function create({ engine }) {
    const { context, schema } = engine;
    const radicals = loadRadicals(userDataDir,
                                  schema.schemaId === "sbxm" ? "/lua/sbxlm/sbxmcf.txt"
                                                             : "/lua/sbxlm/radicals.txt");
    const tags = schema.config.get("reverse_lookup/tags") ?? [];

    return {
        tagsMatch: (segment) => tags.some((tag) => segment.hasTag(tag)),

        *filter(translation) {
            const segment = context.segment;
            const input = segment
                ? context.input.slice(segment.start, segment.end)
                : "";
            const dedupe = segment !== null && segment.hasTag("sbfc");

            for (const candidate of translation) {
                let comment = candidate.comment;
                if (dedupe && input && comment) {
                    comment = cleanComment(comment, input);
                }
                const radical = radicals.get(candidate.text);
                if (radical !== undefined) {
                    comment = `${comment} [${radical}]`;
                }
                yield comment === candidate.comment
                    ? candidate
                    : candidate.with({ comment });
            }
        },
    };
}
