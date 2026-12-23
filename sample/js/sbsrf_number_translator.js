// SPDX-License-Identifier: GPL-3.0-only
// Port of sbsrf's number translator: "o" followed by digits gives the number
// in lower and upper Chinese, and a code like "o2026n1y1r" spells the
// characters one by one.

const READINGS = {
    "0": "零", "1": "一", "2": "二", "3": "三", "4": "四",
    "5": "五", "6": "六", "7": "七", "8": "八", "9": "九",
    s: "十", b: "百", q: "千", w: "万", n: "年", y: "月",
    r: "日", d: "点", i: "亿", f: "分", m: "秒",
};

const FORMS = [
    {
        comment: " 小写",
        digits: ["零", "一", "二", "三", "四", "五", "六", "七", "八", "九"],
        places: ["", "十", "百", "千"],
        groups: ["", "万", "亿", "万亿", "亿亿"],
    },
    {
        comment: " 大写",
        digits: ["零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"],
        places: ["", "拾", "佰", "仟"],
        groups: ["", "万", "亿", "万亿", "亿亿"],
    },
];

function readGroup(form, text) {
    let result = "";
    let place = 0;
    let zero = true;
    while (text.length) {
        const digit = Number(text.slice(-1));
        if (digit !== 0) {
            result = form.digits[digit] + form.places[place] + result;
            zero = false;
        } else if (!zero) {
            result = form.digits[0] + result;
            zero = true;
        }
        place += 1;
        text = text.slice(0, -1);
    }
    return { short: place < 4, text: result };
}

function readNumber(form, text) {
    let result = "";
    let group = 0;
    let zero = false;
    text = text.replace(/^0+/, "");
    if (!text) return form.digits[0];
    while (text.length) {
        const part = readGroup(form, text.slice(-4));
        if (part.text) {
            result = zero && result
                ? part.text + form.groups[group] + form.digits[0] + result
                : part.text + form.groups[group] + result;
        }
        zero = part.short;
        group += 1;
        text = text.slice(0, -4);
    }
    return result;
}

function spell(text) {
    let result = "";
    for (const ch of text) result += READINGS[ch] ?? ch;
    return result;
}

export function create() {
    return {
        *translate(input, segment) {
            if (!input.startsWith("o")) return;
            const value = input.slice(1);
            if (/^\d+$/.test(value)) {
                for (const form of FORMS) {
                    yield {
                        text: readNumber(form, value),
                        comment: form.comment,
                        type: "number",
                    };
                }
                return;
            }
            if (!/[0-9]+\w/.test(value)) return;
            const text = spell(value);
            yield { text, comment: "", type: "number" };
            if (text.includes("零")) {
                yield { text: text.replace(/零/g, "〇"), comment: "", type: "number" };
            }
        },
    };
}
