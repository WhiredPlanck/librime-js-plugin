// Date helpers. The engine has no Intl, so formatting is done by hand; see
// doc/js-api.md.

const pad = (value, width = 2) => String(value).padStart(width, "0");

export function isoDate(date = new Date()) {
    return [
        date.getFullYear(),
        pad(date.getMonth() + 1),
        pad(date.getDate()),
    ].join("-");
}

export function chineseDate(date = new Date()) {
    return `${date.getFullYear()}年${date.getMonth() + 1}月${date.getDate()}日`;
}

export function clockTime(date = new Date()) {
    return [
        pad(date.getHours()),
        pad(date.getMinutes()),
        pad(date.getSeconds()),
    ].join(":");
}
