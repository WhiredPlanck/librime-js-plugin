// Optional single-file layout: components exported from rime.js instead of one
// module per file. Only needed when a name does not resolve to a module in
// js/, so everything below could just as well live in its own file.

import { isoDate } from "./js/utils/date.js";

export function filestamp_translator() {
    return {
        *translate(input) {
            if (input !== "filestamp") return;
            yield { text: `${isoDate()} sample` };
        },
    };
}
