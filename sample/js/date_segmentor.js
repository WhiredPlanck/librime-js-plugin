// SPDX-License-Identifier: GPL-3.0-only
// Recognises a literal date such as "2026-01-31" as one segment tagged
// "date", so the date translator can act on the whole input at once.

const DATE = /^\d{4}-\d{2}-\d{2}/;

export function create() {
    return {
        segment(segmentation) {
            const match = DATE.exec(segmentation.input);
            if (!match) return;
            return {
                segments: [{ start: 0, end: match[0].length, tags: ["date"] }],
            };
        },
    };
}
