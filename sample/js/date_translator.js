// SPDX-License-Identifier: GPL-3.0-only
import { chineseDate, isoDate } from "./utils/date.js";

export function create() {
    return {
        *translate(input) {
            if (input !== "date") return;
            yield { text: isoDate() };
            yield { text: chineseDate() };
        },
    };
}
