// SPDX-License-Identifier: GPL-3.0-only
// Drops single-character candidates from the abc segment and marks the rest,
// consuming the upstream translation lazily instead of copying it.

export function create() {
    return {
        tagsMatch(segment) {
            return segment.tags.includes("abc");
        },
        *filter(translation) {
            for (const candidate of translation) {
                if (candidate.text.length < 2) continue;
                yield candidate.with({ comment: candidate.comment || "筛" });
            }
        },
    };
}
