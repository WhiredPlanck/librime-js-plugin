// Tokenizer for the supported JavaScript expression subset.

import { syntaxError } from "./errors.js";

const IDENTIFIER_START = /[$_\p{ID_Start}]/u;
const IDENTIFIER_PART = /[$\u200C\u200D\p{ID_Continue}]/u;
const IDENTIFIER_NAME =
    /^[$_\p{ID_Start}][$\u200C\u200D\p{ID_Continue}]*$/u;
const NUMBER = /^(?:0[xX][0-9a-fA-F]+|(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)/;
const MULTI_SYMBOLS = [
    "===", "!==", "**", "=>", "&&", "||", "??", "<=", ">=", "==", "!=",
];
const SINGLE_SYMBOLS = new Set([
    "+", "-", "*", "/", "%", "!", "<", ">", "=", "?", ":",
    ".", ",", "(", ")", "[", "]", "{", "}",
]);

export const RESERVED_WORDS = new Set([
    "await", "break", "case", "catch", "class", "const", "continue",
    "debugger", "default", "delete", "do", "else", "enum", "export",
    "extends", "false", "finally", "for", "function", "if", "import",
    "implements", "in", "instanceof", "interface", "let", "new", "null",
    "package", "private", "protected", "public", "return", "static",
    "super", "switch", "this", "throw", "true", "try", "typeof", "var",
    "void", "while", "with", "yield",
]);

export function isIdentifierName(name) {
    return typeof name === "string" && IDENTIFIER_NAME.test(name);
}

function codePointAt(source, position) {
    const point = source.codePointAt(position);
    return {
        char: String.fromCodePoint(point),
        length: point > 0xffff ? 2 : 1,
    };
}

function isIdentifierStartAt(source, position) {
    if (position >= source.length) return false;
    return IDENTIFIER_START.test(codePointAt(source, position).char);
}

function isIdentifierPartAt(source, position) {
    if (position >= source.length) return false;
    return IDENTIFIER_PART.test(codePointAt(source, position).char);
}

function readIdentifier(source, start) {
    let position = start;
    while (position < source.length && isIdentifierPartAt(source, position)) {
        position += codePointAt(source, position).length;
    }
    return { value: source.slice(start, position), end: position };
}

function readNumber(source, start) {
    const match = NUMBER.exec(source.slice(start));
    if (!match) throw syntaxError("invalid numeric literal", start);
    const text = match[0];
    const end = start + text.length;
    if (isIdentifierPartAt(source, end) || /^0[0-9]/.test(text)) {
        throw syntaxError("invalid numeric literal", start);
    }
    return { value: Number(text), end };
}

function readHexDigits(source, position, count, start) {
    const digits = source.slice(position, position + count);
    if (digits.length !== count || !/^[0-9a-fA-F]+$/.test(digits)) {
        throw syntaxError("invalid hexadecimal escape", start);
    }
    return parseInt(digits, 16);
}

function readUnicodeEscape(source, position, start) {
    if (source[position] !== "{") {
        return {
            value: String.fromCharCode(
                readHexDigits(source, position, 4, start)),
            end: position + 4,
        };
    }
    const closing = source.indexOf("}", position + 1);
    if (closing < 0) throw syntaxError("unterminated unicode escape", start);
    const digits = source.slice(position + 1, closing);
    if (!/^[0-9a-fA-F]+$/.test(digits)) {
        throw syntaxError("invalid unicode escape", start);
    }
    const codePoint = parseInt(digits, 16);
    if (codePoint > 0x10ffff) {
        throw syntaxError("unicode escape is out of range", start);
    }
    return { value: String.fromCodePoint(codePoint), end: closing + 1 };
}

function readString(source, start) {
    const quote = source[start];
    let position = start + 1;
    let value = "";
    while (position < source.length) {
        const char = source[position];
        if (char === quote) return { value, end: position + 1 };
        if (char === "\n" || char === "\r") {
            throw syntaxError("unterminated string literal", start);
        }
        if (char !== "\\") {
            value += char;
            position += 1;
            continue;
        }
        position += 1;
        if (position >= source.length) {
            throw syntaxError("unterminated string literal", start);
        }
        const escaped = source[position];
        position += 1;
        if (escaped === "n") value += "\n";
        else if (escaped === "r") value += "\r";
        else if (escaped === "t") value += "\t";
        else if (escaped === "b") value += "\b";
        else if (escaped === "f") value += "\f";
        else if (escaped === "v") value += "\v";
        else if (escaped === "0") {
            if (/[0-9]/.test(source[position] ?? "")) {
                throw syntaxError(
                    "legacy octal escape sequences are not allowed",
                    position - 2);
            }
            value += "\0";
        } else if (escaped >= "1" && escaped <= "9") {
            throw syntaxError(
                "legacy octal escape sequences are not allowed",
                position - 2);
        } else if (escaped === "\n") continue;
        else if (escaped === "\r") {
            if (source[position] === "\n") position += 1;
        } else if (escaped === "x") {
            value += String.fromCharCode(
                readHexDigits(source, position, 2, position - 2));
            position += 2;
        } else if (escaped === "u") {
            const unicode = readUnicodeEscape(source, position, position - 2);
            value += unicode.value;
            position = unicode.end;
        } else if (escaped === "'" || escaped === "\"" ||
                   escaped === "\\") {
            value += escaped;
        } else {
            value += escaped;
        }
    }
    throw syntaxError("unterminated string literal", start);
}

function readSymbol(source, position) {
    const rest = source.slice(position);
    for (const symbol of MULTI_SYMBOLS) {
        if (rest.startsWith(symbol)) return symbol;
    }
    const char = source[position];
    if (SINGLE_SYMBOLS.has(char)) return char;
    return null;
}

export function tokenize(source) {
    const tokens = [];
    let position = 0;
    while (position < source.length) {
        const char = source[position];
        if (/\s/.test(char)) {
            position += 1;
            continue;
        }
        if (char === "/" &&
            (source[position + 1] === "/" || source[position + 1] === "*")) {
            throw syntaxError("comments are not supported", position);
        }
        if (char === "\"" || char === "'") {
            const string = readString(source, position);
            tokens.push({ kind: "string", value: string.value, pos: position });
            position = string.end;
            continue;
        }
        if (char === "`") {
            throw syntaxError("template literals are not supported", position);
        }
        if (/[0-9]/.test(char) ||
            (char === "." && /[0-9]/.test(source[position + 1] ?? ""))) {
            const number = readNumber(source, position);
            tokens.push({ kind: "number", value: number.value, pos: position });
            position = number.end;
            continue;
        }
        if (isIdentifierStartAt(source, position)) {
            const identifier = readIdentifier(source, position);
            tokens.push({
                kind: "identifier",
                value: identifier.value,
                pos: position,
            });
            position = identifier.end;
            continue;
        }
        const symbol = readSymbol(source, position);
        if (!symbol) {
            if (char === ";") {
                throw syntaxError("statements and ';' are not supported",
                    position);
            }
            throw syntaxError(`unsupported character '${char}'`, position);
        }
        tokens.push({ kind: "symbol", value: symbol, pos: position });
        position += symbol.length;
    }
    tokens.push({ kind: "eof", value: "", pos: source.length });
    return tokens;
}
