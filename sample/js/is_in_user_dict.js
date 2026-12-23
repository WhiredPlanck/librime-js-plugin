// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's is_in_user_dict: a star marks the candidates that are (or
// are not) already in the user dictionary. rime reports that through the
// candidate type, so this needs no dictionary handle of its own.

function cleanName(name) {
    return name.replace(/^\*/, "");
}

export function create({ engine, name }) {
    const section = cleanName(name);
    const marked = engine.schema.config.getBool(section) ?? false;
    const userTypes = new Set(["user_table", "user_phrase"]);

    return {
        *filter(translation) {
            for (const candidate of translation) {
                if (userTypes.has(candidate.type) === marked) {
                    yield candidate.with({ comment: candidate.comment + "*" });
                } else {
                    yield candidate;
                }
            }
        },
    };
}