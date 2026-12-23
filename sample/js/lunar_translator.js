// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's lunar translator. It answers the configured prefix (today)
// and dates tagged by a recognizer, e.g. N20240101. The lunar arithmetic is in
// utils/lunar.js; this component only parses the config and formats candidates.

import { formatLunar, solarToLunar, templateFields } from "./utils/lunar.js";

function cleanName(name) {
    return name.replace(/^\*/, "");
}

function today() {
    const now = new Date();
    return [now.getFullYear(), now.getMonth() + 1, now.getDate()];
}

export function create({ engine, name }) {
    const config = engine.schema.config;
    const section = cleanName(name);
    const prefix = config.getString(section) ?? "lunar";
    const template =
        config.getString(section + "_template") ??
        "{干支年}{生肖}年{俗称农历月}{农历日}";
    const tag = "gregorian_to_lunar";

    return {
        *translate(input, segment) {
            let date = null;
            if (input === prefix) {
                date = today();
            } else if (segment.hasTag(tag)) {
                const digits = (input.match(/\d+/) ?? [""])[0];
                if (digits.length < 8) {
                    yield {
                        text: "输入完整的日期",
                        comment: "YYYYMMDD",
                        type: "lunar",
                        quality: 99999,
                    };
                    return;
                }
                date = [
                    Number(digits.slice(0, 4)),
                    Number(digits.slice(4, 6)),
                    Number(digits.slice(6, 8)),
                ];
            }
            if (!date) return;
            if (date[0] < 1900 || date[0] > 2100) {
                yield {
                    text: "错误",
                    comment: "仅支持1900-2100之间的日期",
                    type: "lunar",
                    quality: 99999,
                };
                return;
            }
            const lunar = solarToLunar(date[0], date[1], date[2]);
            if (!lunar) {
                yield {
                    text: "错误",
                    comment: "未找到对应的农历信息",
                    type: "lunar",
                    quality: 99999,
                };
                return;
            }
            const fields = templateFields(lunar);
            yield {
                text: formatLunar(lunar, template),
                comment: fields.节气
                    ? fields.星期 + " " + fields.节气
                    : fields.星期,
                type: "lunar",
                quality: 99999,
            };
        },
    };
}