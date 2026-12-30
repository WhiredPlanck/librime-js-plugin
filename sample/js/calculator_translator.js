// SPDX-License-Identifier: GPL-3.0-only
// A calculator translator that evaluates JavaScript expressions safely. The
// expression module parses input into an AST and interprets it with a
// whitelist; no eval() or JS engine string compilation is involved.
//
// A recognizer pattern puts the segment under the "calculator" tag:
//
//   recognizer/patterns/calculator: "^=.*$"
//
//   calculator_translator:
//     prefix: "="
//     show_prefix: false
//     result_comment: "计算"
//     equation_comment: "算式"
//     error_comment: "无法计算"

import { expression, formatValue } from "./utils/expression.js";

function errorMessage(error) {
    return error instanceof Error ? error.message : String(error);
}

export function create({ engine, namespace }) {
    const config = engine.schema.config;
    const prefix = config.getString(`${namespace}/prefix`) ?? "=";
    const showPrefix = config.getBool(`${namespace}/show_prefix`) ?? false;
    const resultComment =
        config.getString(`${namespace}/result_comment`) ?? "计算";
    const equationComment =
        config.getString(`${namespace}/equation_comment`) ?? "算式";
    const errorComment =
        config.getString(`${namespace}/error_comment`) ?? "无法计算";
    const evaluator = expression();

    return {
        *translate(input, segment) {
            if (!segment.tags.includes("calculator")) return;
            if (!input.startsWith(prefix)) return;
            const source = input.slice(prefix.length);
            if (!source.trim()) return;

            const preedit = showPrefix ? source : undefined;
            try {
                const result = formatValue(evaluator.evaluate(source));
                yield {
                    text: result,
                    comment: resultComment,
                    preedit,
                    quality: 100000,
                };
                yield {
                    text: `${source}=${result}`,
                    comment: equationComment,
                    preedit,
                };
            } catch (error) {
                yield {
                    text: source,
                    comment: `${errorComment}：${errorMessage(error)}`,
                };
            }
        },
    };
}
