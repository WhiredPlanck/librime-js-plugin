// SPDX-License-Identifier: GPL-3.0-only
// Port of sbsrf's datetime translator. It answers five short codes with
// several date, time, weekday and lunar forms.

import { solarToLunar } from "./utils/lunar.js";

const WEEKDAYS = ["日", "一", "二", "三", "四", "五", "六"];

function pad(value, width = 2) {
    return String(value).padStart(width, "0");
}

function dateParts(now) {
    return [now.getFullYear(), now.getMonth() + 1, now.getDate()];
}

function clean(text) {
    return text.replace(/([年月日时分])0(\d)/g, "$1$2");
}

function timezone(now) {
    const minutes = -now.getTimezoneOffset();
    const sign = minutes < 0 ? "-" : "+";
    const absolute = Math.abs(minutes);
    return `${sign}${pad(Math.floor(absolute / 60))}:${pad(absolute % 60)}`;
}

function lunarToday() {
    const now = new Date();
    const lunar = solarToLunar(...dateParts(now));
    return lunar;
}

export function create() {
    return {
        *translate(input) {
            const now = new Date();
            if (input === "orq") {
                const [year, month, day] = dateParts(now);
                yield { text: clean(`${year}年${pad(month)}月${pad(day)}日`), type: "datetime" };
                yield { text: `${year}-${pad(month)}-${pad(day)}`, type: "datetime" };
                yield { text: `${year}${pad(month)}${pad(day)}`, type: "datetime" };
            } else if (input === "osj") {
                const h = pad(now.getHours());
                const m = pad(now.getMinutes());
                const s = pad(now.getSeconds());
                yield { text: clean(`${h}时${m}分${s}秒`), type: "datetime" };
                yield { text: `${h}:${m}:${s}`, type: "datetime" };
                yield { text: `${h}${m}${s}`, type: "datetime" };
            } else if (input === "oxq") {
                yield { text: `星期${WEEKDAYS[now.getDay()]}`, type: "datetime" };
            } else if (input === "ors") {
                const [year, month, day] = dateParts(now);
                const h = pad(now.getHours());
                const m = pad(now.getMinutes());
                const s = pad(now.getSeconds());
                const chinese = clean(`${year}年${pad(month)}月${pad(day)}日${h}时${m}分${s}秒`);
                yield { text: chinese, type: "datetime" };
                yield {
                    text: chinese.replace("日", `日（星期${WEEKDAYS[now.getDay()]}）`),
                    type: "datetime",
                };
                yield {
                    text: `${year}-${pad(month)}-${pad(day)} ${h}:${m}:${s}`,
                    type: "datetime",
                };
                yield {
                    text: `${year}-${pad(month)}-${pad(day)}T${h}:${m}:${s}${timezone(now)}`,
                    type: "datetime",
                };
                yield { text: `${year}${pad(month)}${pad(day)}${h}${m}${s}`, type: "datetime" };
                yield { text: String(Math.floor(now.getTime() / 1000)), type: "datetime" };
            } else if (input === "onl") {
                const lunar = lunarToday();
                if (lunar) {
                    yield { text: lunar.lunarDate_YMD, type: "datetime" };
                    yield { text: lunar.lunarDate_4, type: "datetime" };
                    yield { text: lunar.lunarDate_3, type: "datetime" };
                }
            }
        },
    };
}