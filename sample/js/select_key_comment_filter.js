// SPDX-License-Identifier: GPL-3.0-only
// Port of sbsrf's select_key_to_comment: each candidate's comment starts with
// the key that selects it, so a user can pick by key without counting rows.
//
// The keys come from the schema's menu/select_keys, which rime exposes as
// engine.schema.selectKeys, so this follows whatever the schema is set to
// rather than hard-coding "12345".

export function create({ engine }) {
    const keys = engine.schema.selectKeys;

    return {
        // Only the abc segment: comments on punctuation or raw input would be
        // noise, and those menus are not navigated by select key.
        tagsMatch(segment) {
            return segment.tags.includes("abc");
        },
        *filter(translation) {
            if (!keys) {
                yield* translation;
                return;
            }
            let index = 0;
            for (const candidate of translation) {
                const key = keys[index % keys.length];
                index += 1;
                // Keep the existing comment, if any, after the key.
                const comment = candidate.comment
                    ? `${key} ${candidate.comment}`
                    : key;
                yield candidate.with({ comment });
            }
        },
    };
}
