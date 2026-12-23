// SPDX-License-Identifier: GPL-3.0-only
// Port of Wanxiang's number conversion translator: after the trigger, a number
// becomes Chinese numerals, an uppercase amount, a grouped number, scientific
// and engineering notation, and other bases.
//
// The trigger is the second character of `recognizer/patterns/number`, which is
// how the original reads it, so a schema that writes "^R-?[0-9]+$" gets "R".
// The candidates are typed "number" and the segment is tagged "number", as the
// schema's other components expect.

const LOWER = ["〇", "一", "二", "三", "四", "五", "六", "七", "八", "九"];
const UPPER = ["零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"];
const LOWER_PLACES = ["", "十", "百", "千"];
const UPPER_PLACES = ["", "拾", "佰", "仟"];
const LOWER_GROUPS = ["", "万", "亿"];
const UPPER_GROUPS = ["", "萬", "億"];
const CURRENCY_PLACES = ["角", "分", "厘", "毫"];
const SUPERSCRIPT = ["⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹"];
const BASE_DIGITS = "0123456789ABCDEF";

function parse(text) {
    if (text === "-") return { kind: "negative" };
    let match = /^(-?\d+):(\d+)$/.exec(text);
    if (match) return { kind: "ratio", left: match[1], right: match[2] };
    match = /^(-?)(\d*)(\.?)(\d*)$/.exec(text);
    if (!match || (match[2] === "" && match[4] === "")) return null;
    return {
        kind: "number",
        negative: match[1] === "-",
        integer: match[2] === "" ? "0" : match[2],
        hasDecimal: match[3] === ".",
        fraction: match[4],
    };
}

function trimZeros(integer) {
    const trimmed = integer.replace(/^0+/, "");
    return trimmed === "" ? "0" : trimmed;
}

function spellGroup(group, digits, places) {
    let result = "";
    let pendingZero = false;
    for (let i = 0; i < group.length; i += 1) {
        const digit = Number(group[i]);
        const place = group.length - i - 1;
        if (digit === 0) {
            if (result !== "") pendingZero = true;
        } else {
            if (pendingZero) {
                result += digits[0];
                pendingZero = false;
            }
            result += digits[digit] + places[place];
        }
    }
    return result;
}

function toChinese(integer, uppercase, groups, suffix = "") {
    const digits = uppercase ? UPPER : LOWER;
    const places = uppercase ? UPPER_PLACES : LOWER_PLACES;
    integer = trimZeros(integer);
    if (integer.length > 12) return "数值超限！";
    if (integer === "0") return digits[0] + suffix;

    const parts = [];
    for (let end = integer.length; end > 0; end -= 4) {
        parts.push(integer.slice(Math.max(0, end - 4), end));
    }

    let result = "";
    let pendingZero = false;
    for (let i = parts.length - 1; i >= 0; i -= 1) {
        const part = parts[i];
        if (Number(part) === 0) {
            if (result !== "") pendingZero = true;
            continue;
        }
        if (result !== "" && (pendingZero || Number(part) < 1000)) {
            result += digits[0];
        }
        result += spellGroup(part, digits, places) + (groups[i] ?? "");
        pendingZero = false;
    }

    if (!uppercase) result = result.replace(/^一十/, "十");
    return result + suffix;
}

function spellDigits(text, uppercase) {
    const digits = uppercase ? UPPER : LOWER;
    let result = "";
    for (const character of text) {
        if (!/\d/.test(character)) return "";
        result += digits[Number(character)];
    }
    return result;
}

function currencyFraction(fraction, uppercase) {
    const digits = uppercase ? UPPER : LOWER;
    const text = fraction.slice(0, CURRENCY_PLACES.length).replace(/0+$/, "");
    if (text === "") return "整";

    let result = "";
    let pendingZero = false;
    for (let i = 0; i < text.length; i += 1) {
        const digit = Number(text[i]);
        if (digit === 0) {
            if (result !== "") pendingZero = true;
        } else {
            if (pendingZero) {
                result += digits[0];
                pendingZero = false;
            } else if (result === "" && i > 0) {
                result += digits[0];
            }
            result += digits[digit] + CURRENCY_PLACES[i];
        }
    }
    return result;
}

function grouped(integer) {
    integer = trimZeros(integer);
    const parts = [];
    while (integer.length > 3) {
        parts.unshift(integer.slice(-3));
        integer = integer.slice(0, -3);
    }
    parts.unshift(integer);
    return parts.join(",");
}

function groupedNumber(number) {
    const sign = number.negative ? "-" : "";
    const fraction = number.hasDecimal ? `.${number.fraction}` : "";
    return sign + grouped(number.integer) + fraction;
}

function fixedCurrency(number) {
    if (number.fraction.length > 2) return null;
    const fraction = number.fraction.padEnd(2, "0");
    return `￥${grouped(number.integer)}.${fraction}`;
}

function accountingNegative(number) {
    if (!number.negative || number.fraction.length > 2) return null;
    const fraction = number.fraction.padEnd(2, "0");
    return `(${grouped(number.integer)}.${fraction})`;
}

function superscript(integer) {
    let text = String(integer);
    let result = "";
    if (text.startsWith("-")) {
        result = "⁻";
        text = text.slice(1);
    }
    for (const character of text) result += SUPERSCRIPT[Number(character)];
    return result;
}

function scientificParts(number) {
    const integer = number.integer;
    const combined = integer + number.fraction;
    const first = combined.search(/[1-9]/);
    if (first < 0) return null;

    const exponent = integer.length - first - 1;
    let significant = combined.slice(first);
    if (!number.hasDecimal) significant = significant.replace(/0+$/, "");
    if (significant === "") significant = "0";
    return { significant, exponent };
}

function coefficientOf(significant, count, negative) {
    let coefficient = significant.slice(0, count);
    if (significant.length > count) {
        coefficient += `.${significant.slice(count)}`;
    }
    return (negative ? "-" : "") + coefficient;
}

function scientific(number) {
    const parts = scientificParts(number);
    if (!parts) return null;
    return coefficientOf(parts.significant, 1, number.negative) +
           `×10${superscript(parts.exponent)}`;
}

function eNotation(number) {
    const parts = scientificParts(number);
    if (!parts) return null;
    const sign = parts.exponent >= 0 ? "+" : "-";
    const exponent = String(Math.abs(parts.exponent)).padStart(2, "0");
    return `${coefficientOf(parts.significant, 1, number.negative)}E${sign}${exponent}`;
}

function engineering(number) {
    const parts = scientificParts(number);
    if (!parts) return null;
    const exponent = Math.floor(parts.exponent / 3) * 3;
    const integerDigits = parts.exponent - exponent + 1;
    const significant = parts.significant.padEnd(integerDigits, "0");
    return coefficientOf(significant, integerDigits, number.negative) +
           `×10${superscript(exponent)}`;
}

function toBase(integer, base) {
    integer = trimZeros(integer);
    if (integer === "0") return "0";

    let result = "";
    let current = integer;
    while (current !== "0") {
        let quotient = "";
        let remainder = 0;
        for (const character of current) {
            const value = remainder * 10 + Number(character);
            const digit = Math.floor(value / base);
            remainder = value % base;
            if (digit !== 0 || quotient !== "") quotient += digit;
        }
        result = BASE_DIGITS[remainder] + result;
        current = quotient === "" ? "0" : quotient;
    }
    return result;
}

function baseCandidates(number) {
    if (number.hasDecimal) return [];
    const sign = number.negative ? "-" : "";
    const integer = trimZeros(number.integer);
    return [
        [sign + "0x" + toBase(integer, 16), "〔十六进制〕"],
        [sign + "0b" + toBase(integer, 2), "〔二进制〕"],
        [sign + "0o" + toBase(integer, 8), "〔八进制〕"],
    ];
}

function ratioCandidates(number) {
    const negative = number.left.startsWith("-");
    const left = negative ? number.left.slice(1) : number.left;
    let leftChinese = toChinese(left, false, LOWER_GROUPS);
    if (negative) leftChinese = "负" + leftChinese;
    const rightChinese = toChinese(number.right, false, LOWER_GROUPS);
    return [
        [`${number.left}:${number.right}`, "〔比例〕"],
        [`${number.left}∶${number.right}`, "〔比例符号〕"],
        [`${leftChinese}比${rightChinese}`, "〔中文比例〕"],
    ];
}

function buildCandidates(text) {
    const number = parse(text);
    if (!number) return [];
    if (number.kind === "negative") return [["-", ""]];
    if (number.kind === "ratio") return ratioCandidates(number);

    const sign = number.negative ? "负" : "";
    const lower = sign + toChinese(number.integer, false, LOWER_GROUPS);
    const upper = sign + toChinese(number.integer, true, UPPER_GROUPS);
    const lowerAmount = sign +
                        toChinese(number.integer, false, LOWER_GROUPS, "元") +
                        currencyFraction(number.fraction, false);
    const upperAmount = sign +
                        toChinese(number.integer, true, LOWER_GROUPS, "元") +
                        currencyFraction(number.fraction, true);

    let lowerPlain = lower;
    let upperPlain = upper;
    if (number.hasDecimal) {
        lowerPlain += `点${spellDigits(number.fraction, false)}`;
        upperPlain += `点${spellDigits(number.fraction, true)}`;
    }

    const candidates = number.negative
        ? [[lowerPlain, "〔小写〕"], [upperPlain, "〔繁体大写〕"]]
        : [[lowerPlain, "〔小写〕"], [upperAmount, "〔大写〕"],
           [upperPlain, "〔繁体大写〕"], [lowerAmount, "〔小写金额〕"]];

    if (number.integer.length > 1 && number.integer.startsWith("0")) {
        let spelling = spellDigits(number.integer, false);
        if (number.hasDecimal) {
            spelling += `点${spellDigits(number.fraction, false)}`;
        }
        if (number.negative) spelling = "负" + spelling;
        candidates.push([spelling, "〔逐位〕"]);
    }

    candidates.push([groupedNumber(number), "〔千分计数〕"]);

    const accounting = number.negative
        ? accountingNegative(number)
        : fixedCurrency(number);
    if (accounting) {
        candidates.push([accounting, number.negative ? "〔会计格式〕" : "〔人民币〕"]);
    }

    const scientificNotation = scientific(number);
    if (scientificNotation) candidates.push([scientificNotation, "〔科学计数〕"]);

    const e = eNotation(number);
    if (e) candidates.push([e, "〔E计数〕"]);

    const engineeringNotation = engineering(number);
    if (engineeringNotation && engineeringNotation !== scientificNotation) {
        candidates.push([engineeringNotation, "〔工程计数〕"]);
    }

    candidates.push(...baseCandidates(number));
    return candidates;
}

export function create({ engine }) {
    const { schema } = engine;
    let trigger;

    function triggerKey() {
        if (trigger === undefined) {
            trigger = (schema.config.getString("recognizer/patterns/number") ?? "")
                          .slice(1, 2);
        }
        return trigger;
    }

    return {
        *translate(input, segment) {
            const key = triggerKey();
            if (key === "" || input[0] !== key) return;

            const candidates = buildCandidates(input.slice(1));
            if (candidates.length === 0) return;

            segment.addTag("number");
            for (const [text, comment] of candidates) {
                yield { text, comment, type: "number" };
            }
        },
    };
}
