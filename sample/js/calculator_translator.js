// SPDX-License-Identifier: GPL-3.0-only
// A calculator translator after the fashion of rime-ice's, which evaluates the
// text following a prefix. That one hands the expression to Lua's load(); this
// parses it instead, so no eval is involved and a typo cannot become code.
//
// A recognizer pattern puts the segment under the "calculator" tag:
//
//   recognizer/patterns/calculator: "^=.*$"
//
//   calculator_translator:
//     prefix: "="
//     showPrefix: false   # keep the typed expression in the preedit

export function create({ engine, namespace }) {
    const config = engine.schema.config;
    const prefix = config.getString(`${namespace}/prefix`) ?? "=";
    const showPrefix = config.getBool(`${namespace}/showPrefix`) ?? false;

    // Recursive descent: expression := term (('+'|'-') term)*, term := factor
    // (('*'|'/'|'%') factor)*, factor := number | '(' expression ')' | '-' factor
    function evaluate(source) {
        let at = 0;
        const text = source.replace(/\s+/g, "");

        function parseExpression() {
            let value = parseTerm();
            while (at < text.length) {
                const op = text[at];
                if (op !== "+" && op !== "-") break;
                at += 1;
                const right = parseTerm();
                value = op === "+" ? value + right : value - right;
            }
            return value;
        }

        function parseTerm() {
            let value = parseFactor();
            while (at < text.length) {
                const op = text[at];
                if (op !== "*" && op !== "/" && op !== "%") break;
                at += 1;
                const right = parseFactor();
                if (op === "*") value *= right;
                else if (op === "/") value /= right;
                else value %= right;
            }
            return value;
        }

        function parseFactor() {
            if (text[at] === "-") {
                at += 1;
                return -parseFactor();
            }
            if (text[at] === "(") {
                at += 1;
                const value = parseExpression();
                if (text[at] !== ")") throw new Error("unbalanced parenthesis");
                at += 1;
                return value;
            }
            const match = /^\d+(\.\d+)?/.exec(text.slice(at));
            if (!match) throw new Error("expected a number");
            at += match[0].length;
            return Number.parseFloat(match[0]);
        }

        const value = parseExpression();
        if (at !== text.length) throw new Error("trailing input");
        if (!Number.isFinite(value)) throw new Error("not a finite number");
        return value;
    }

    return {
        *translate(input, segment) {
            if (!segment.tags.includes("calculator")) return;
            if (!input.startsWith(prefix)) return;
            const expression = input.slice(prefix.length);
            if (!expression) return;

            try {
                const result = evaluate(expression);
                // Sorted above the dictionaries, which is what a prefix like
                // "=" is for: the result the user just asked for comes first.
                yield {
                    text: String(result),
                    comment: "计算",
                    preedit: showPrefix ? expression : undefined,
                    quality: 100000,
                };
                yield {
                    text: `${expression}=${result}`,
                    comment: "算式",
                    preedit: showPrefix ? expression : undefined,
                };
            } catch (error) {
                yield { text: expression, comment: `无法计算：${error.message}` };
            }
        },
    };
}
