// Parser for the supported JavaScript expression subset.

import { limitError, syntaxError } from "./errors.js";
import { RESERVED_WORDS, tokenize } from "./lexer.js";
import { FORBIDDEN_KEYS } from "./values.js";

function isBindingIdentifier(token) {
    return token.kind === "identifier" &&
        !RESERVED_WORDS.has(token.value) &&
        token.value !== "undefined" &&
        token.value !== "eval" &&
        token.value !== "arguments";
}

function createParser(tokens, limits) {
    let index = 0;
    let nodes = 0;
    let depth = 0;

    function current(offset = 0) {
        return tokens[Math.min(index + offset, tokens.length - 1)];
    }

    function advance() {
        const token = current();
        index += 1;
        return token;
    }

    function matchSymbol(value) {
        if (current().kind !== "symbol" || current().value !== value) {
            return false;
        }
        index += 1;
        return true;
    }

    function expectSymbol(value) {
        const token = current();
        if (token.kind !== "symbol" || token.value !== value) {
            throw syntaxError(`expected '${value}'`, token.pos);
        }
        index += 1;
        return token;
    }

    function makeNode(type, fields) {
        nodes += 1;
        if (nodes > limits.maxNodes) {
            throw limitError("maxNodes", limits.maxNodes);
        }
        return Object.freeze({ type, ...fields });
    }

    function enterDepth() {
        depth += 1;
        if (depth > limits.maxDepth) {
            throw limitError("maxDepth", limits.maxDepth);
        }
    }

    function leaveDepth() {
        depth -= 1;
    }

    function parseArrowBody() {
        if (isSymbol("{")) {
            throw syntaxError(
                "arrow function body must be an expression; wrap object literals in parentheses",
                current().pos);
        }
        return parseExpression();
    }

    function tryParseArrow() {
        const token = current();
        if (isBindingIdentifier(token) &&
            current(1).kind === "symbol" &&
            current(1).value === "=>") {
            index += 2;
            const body = parseArrowBody();
            return makeNode("ArrowFunctionExpression", {
                params: Object.freeze([token.value]),
                body,
            });
        }
        if (token.kind !== "symbol" || token.value !== "(") return null;
        const saved = index;
        index += 1;
        const params = [];
        let duplicate = null;
        if (!matchSymbol(")")) {
            while (true) {
                const parameter = current();
                if (!isBindingIdentifier(parameter)) {
                    index = saved;
                    return null;
                }
                if (!duplicate && params.includes(parameter.value)) {
                    duplicate = parameter;
                }
                params.push(parameter.value);
                index += 1;
                if (matchSymbol(")")) break;
                if (!matchSymbol(",")) {
                    index = saved;
                    return null;
                }
            }
        }
        if (!matchSymbol("=>")) {
            index = saved;
            return null;
        }
        if (duplicate) {
            throw syntaxError(
                `duplicate parameter name '${duplicate.value}'`,
                duplicate.pos);
        }
        const body = parseArrowBody();
        return makeNode("ArrowFunctionExpression", {
            params: Object.freeze(params),
            body,
        });
    }

    function parseExpression() {
        enterDepth();
        try {
            const arrow = tryParseArrow();
            if (arrow) return arrow;
            return parseConditional();
        } finally {
            leaveDepth();
        }
    }

    function parseConditional() {
        const test = parseCoalesce();
        if (!matchSymbol("?")) return test;
        const consequent = parseExpression();
        expectSymbol(":");
        const alternate = parseExpression();
        return makeNode("ConditionalExpression", {
            test,
            consequent,
            alternate,
        });
    }

    function isUngroupedLogical(node) {
        return node.type === "LogicalExpression" &&
            (node.operator === "&&" || node.operator === "||");
    }

    function parseCoalesce() {
        let node = parseLogicalOr();
        while (isSymbol("??")) {
            const operator = advance();
            if (isUngroupedLogical(node)) {
                throw syntaxError(
                    "cannot mix '??' with '&&' or '||' without parentheses",
                    operator.pos);
            }
            const right = parseLogicalOr();
            if (isUngroupedLogical(right)) {
                throw syntaxError(
                    "cannot mix '??' with '&&' or '||' without parentheses",
                    operator.pos);
            }
            node = makeNode("LogicalExpression", {
                operator: "??",
                left: node,
                right,
            });
        }
        return node;
    }

    function isSymbol(value) {
        return current().kind === "symbol" && current().value === value;
    }

    function parseLeftAssociative(next, operators, type) {
        let node = next();
        while (current().kind === "symbol" &&
               operators.includes(current().value)) {
            const operator = advance().value;
            const right = next();
            node = makeNode(type, { operator, left: node, right });
        }
        return node;
    }

    function parseLogicalOr() {
        return parseLeftAssociative(parseLogicalAnd, ["||"],
            "LogicalExpression");
    }

    function parseLogicalAnd() {
        return parseLeftAssociative(parseEquality, ["&&"],
            "LogicalExpression");
    }

    function parseEquality() {
        let node = parseRelational();
        while (current().kind === "symbol") {
            const operator = current().value;
            if (operator === "==" || operator === "!=") {
                throw syntaxError(
                    "loose equality is not supported; use '===' or '!=='",
                    current().pos);
            }
            if (operator !== "===" && operator !== "!==") break;
            advance();
            const right = parseRelational();
            node = makeNode("BinaryExpression", { operator, left: node, right });
        }
        return node;
    }

    function parseRelational() {
        return parseLeftAssociative(parseAdditive,
            ["<", "<=", ">", ">="], "BinaryExpression");
    }

    function parseAdditive() {
        return parseLeftAssociative(parseMultiplicative,
            ["+", "-"], "BinaryExpression");
    }

    function parseMultiplicative() {
        return parseLeftAssociative(parseExponent,
            ["*", "/", "%"], "BinaryExpression");
    }

    function parseExponent() {
        const first = parseUnary();
        if (!isSymbol("**")) return first;
        const values = [first];
        while (isSymbol("**")) {
            const operator = advance();
            const left = values[values.length - 1];
            if (left.type === "UnaryExpression") {
                throw syntaxError(
                    "unary expression cannot be the left operand of '**'; use parentheses",
                    operator.pos);
            }
            values.push(parseUnary());
        }
        let node = values[values.length - 1];
        for (let position = values.length - 2; position >= 0; --position) {
            node = makeNode("BinaryExpression", {
                operator: "**",
                left: values[position],
                right: node,
            });
        }
        return node;
    }

    function parseUnary() {
        const operators = [];
        while (true) {
            const token = current();
            if (token.kind === "symbol" &&
                (token.value === "!" || token.value === "+" ||
                 token.value === "-")) {
                operators.push(token.value);
                index += 1;
            } else if (token.kind === "identifier" &&
                       token.value === "typeof") {
                operators.push("typeof");
                index += 1;
            } else {
                break;
            }
        }
        let node = parsePostfix();
        for (let position = operators.length - 1; position >= 0; --position) {
            node = makeNode("UnaryExpression", {
                operator: operators[position],
                argument: node,
            });
        }
        return node;
    }

    function parsePostfix() {
        let node = parsePrimary();
        while (true) {
            if (matchSymbol(".")) {
                const property = current();
                if (property.kind !== "identifier") {
                    throw syntaxError("expected property name after '.'",
                        property.pos);
                }
                index += 1;
                node = makeNode("MemberExpression", {
                    object: node,
                    property: property.value,
                    computed: false,
                });
            } else if (matchSymbol("[")) {
                const property = parseExpression();
                expectSymbol("]");
                node = makeNode("MemberExpression", {
                    object: node,
                    property,
                    computed: true,
                });
            } else if (matchSymbol("(")) {
                const args = [];
                if (!matchSymbol(")")) {
                    while (true) {
                        args.push(parseExpression());
                        if (matchSymbol(")")) break;
                        expectSymbol(",");
                        if (matchSymbol(")")) break;
                    }
                }
                node = makeNode("CallExpression", {
                    callee: node,
                    args: Object.freeze(args),
                });
            } else {
                break;
            }
        }
        return node;
    }

    function parseArrayLiteral() {
        expectSymbol("[");
        const elements = [];
        if (!matchSymbol("]")) {
            while (true) {
                elements.push(parseExpression());
                if (matchSymbol("]")) break;
                expectSymbol(",");
                if (matchSymbol("]")) break;
            }
        }
        if (elements.length > limits.maxArrayLength) {
            throw limitError("maxArrayLength", limits.maxArrayLength);
        }
        return makeNode("ArrayExpression", {
            elements: Object.freeze(elements),
        });
    }

    function parseObjectProperty() {
        const token = current();
        if (matchSymbol("[")) {
            const key = parseExpression();
            expectSymbol("]");
            expectSymbol(":");
            const value = parseExpression();
            return makeNode("ObjectProperty", {
                key,
                computed: true,
                value,
            });
        }
        let key;
        if (token.kind === "identifier" || token.kind === "string") {
            key = token.value;
        } else if (token.kind === "number") {
            key = String(token.value);
        } else {
            throw syntaxError("expected object property key", token.pos);
        }
        index += 1;
        if (key.length > limits.maxStringLength) {
            throw limitError("maxStringLength", limits.maxStringLength);
        }
        if (FORBIDDEN_KEYS.has(key)) {
            throw syntaxError(`property '${key}' is not allowed`, token.pos);
        }
        expectSymbol(":");
        const value = parseExpression();
        return makeNode("ObjectProperty", {
            key,
            computed: false,
            value,
        });
    }

    function parseObjectLiteral() {
        expectSymbol("{");
        const properties = [];
        if (!matchSymbol("}")) {
            while (true) {
                properties.push(parseObjectProperty());
                if (matchSymbol("}")) break;
                expectSymbol(",");
                if (matchSymbol("}")) break;
            }
        }
        if (properties.length > limits.maxArrayLength) {
            throw limitError("maxArrayLength", limits.maxArrayLength);
        }
        return makeNode("ObjectExpression", {
            properties: Object.freeze(properties),
        });
    }

    function parsePrimary() {
        const token = current();
        if (token.kind === "number" || token.kind === "string") {
            if (token.kind === "string" &&
                token.value.length > limits.maxStringLength) {
                throw limitError("maxStringLength", limits.maxStringLength);
            }
            index += 1;
            return makeNode("Literal", { value: token.value });
        }
        if (token.kind === "identifier") {
            if (token.value === "true" || token.value === "false") {
                index += 1;
                return makeNode("Literal", { value: token.value === "true" });
            }
            if (token.value === "null") {
                index += 1;
                return makeNode("Literal", { value: null });
            }
            if (token.value === "undefined") {
                index += 1;
                return makeNode("Literal", { value: undefined });
            }
            if (RESERVED_WORDS.has(token.value)) {
                throw syntaxError(
                    `'${token.value}' is not supported in expressions`,
                    token.pos);
            }
            index += 1;
            return makeNode("Identifier", { name: token.value });
        }
        if (matchSymbol("(")) {
            const expression = parseExpression();
            expectSymbol(")");
            return makeNode("ParenthesizedExpression", { expression });
        }
        if (isSymbol("[")) return parseArrayLiteral();
        if (isSymbol("{")) return parseObjectLiteral();
        const shown = token.kind === "eof" ? "end of input" : token.value;
        throw syntaxError(`unexpected token '${shown}'`, token.pos);
    }

    return {
        parse() {
            const program = parseExpression();
            if (current().kind !== "eof") {
                const token = current();
                if (token.kind === "symbol" && token.value === "=") {
                    throw syntaxError("assignment is not supported", token.pos);
                }
                if (token.kind === "symbol" && token.value === ";") {
                    throw syntaxError("statements are not supported", token.pos);
                }
                throw syntaxError(`unexpected token '${token.value}'`,
                    token.pos);
            }
            return program;
        },
    };
}

export function parse(source, limits) {
    if (typeof source !== "string") {
        throw new TypeError("expression source must be a string");
    }
    if (source.length > limits.maxSourceLength) {
        throw limitError("maxSourceLength", limits.maxSourceLength);
    }
    const tokens = tokenize(source);
    return createParser(tokens, limits).parse();
}
