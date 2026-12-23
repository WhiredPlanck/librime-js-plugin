// SPDX-License-Identifier: GPL-3.0-only
import { numberToChinese } from "./utils/chinese-number.js";

export function create() {
    return {
        *translate(input) {
            // "/123" becomes 壹佰贰拾叁
            if (!input.startsWith("/")) return;
            const number = Number.parseInt(input.slice(1), 10);
            if (Number.isNaN(number) || number <= 0) return;
            yield { text: numberToChinese(number), comment: "大写" };
        },
    };
}
