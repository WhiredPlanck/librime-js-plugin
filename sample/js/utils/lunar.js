// Lunar calendar arithmetic for the Gregorian years 1900-2100.
//
// The table comes from the Hong Kong Observatory data the rime-ice and sbsrf
// components use: for each lunar year it stores the leap month, the Gregorian
// date of the new year, and a 13-bit mask of which months have 30 days. No
// database or time zone is involved.

const BEGIN_YEAR = 1900;

const LUNAR_INFO = [
    [8, 1, 31, 37600], [0, 2, 19, 19168], [0, 2, 8, 42352], [5, 1, 29, 21096],
    [0, 2, 16, 53856], [0, 2, 4, 55632], [4, 1, 25, 27304], [0, 2, 13, 22176],
    [0, 2, 2, 39632], [2, 1, 22, 19176], [0, 2, 10, 19168], [6, 1, 30, 42200],
    [0, 2, 18, 42192], [0, 2, 6, 53840], [5, 1, 26, 54568], [0, 2, 14, 46400],
    [0, 2, 3, 54944], [2, 1, 23, 38608], [0, 2, 11, 38320], [7, 2, 1, 18872],
    [0, 2, 20, 18800], [0, 2, 8, 42160], [5, 1, 28, 45656], [0, 2, 16, 27216],
    [0, 2, 5, 27968], [4, 1, 24, 44456], [0, 2, 13, 11104], [0, 2, 2, 38256],
    [2, 1, 23, 18808], [0, 2, 10, 18800], [6, 1, 30, 25776], [0, 2, 17, 54432],
    [0, 2, 6, 59984], [5, 1, 26, 27976], [0, 2, 14, 23248], [0, 2, 4, 11104],
    [3, 1, 24, 37744], [0, 2, 11, 37600], [7, 1, 31, 51560], [0, 2, 19, 51536],
    [0, 2, 8, 54432], [6, 1, 27, 55888], [0, 2, 15, 46416], [0, 2, 5, 22176],
    [4, 1, 25, 43736], [0, 2, 13, 9680], [0, 2, 2, 37584], [2, 1, 22, 51544],
    [0, 2, 10, 43344], [7, 1, 29, 46248], [0, 2, 17, 27808], [0, 2, 6, 46416],
    [5, 1, 27, 21928], [0, 2, 14, 19872], [0, 2, 3, 42416], [3, 1, 24, 21176],
    [0, 2, 12, 21168], [8, 1, 31, 43344], [0, 2, 18, 59728], [0, 2, 8, 27296],
    [6, 1, 28, 44368], [0, 2, 15, 43856], [0, 2, 5, 19296], [4, 1, 25, 42352],
    [0, 2, 13, 42352], [0, 2, 2, 21088], [3, 1, 21, 59696], [0, 2, 9, 55632],
    [7, 1, 30, 23208], [0, 2, 17, 22176], [0, 2, 6, 38608], [5, 1, 27, 19176],
    [0, 2, 15, 19152], [0, 2, 3, 42192], [4, 1, 23, 53864], [0, 2, 11, 53840],
    [8, 1, 31, 54568], [0, 2, 18, 46400], [0, 2, 7, 46752], [6, 1, 28, 38608],
    [0, 2, 16, 38320], [0, 2, 5, 18864], [4, 1, 25, 42168], [0, 2, 13, 42160],
    [10, 2, 2, 45656], [0, 2, 20, 27216], [0, 2, 9, 27968], [6, 1, 29, 44448],
    [0, 2, 17, 43872], [0, 2, 6, 38256], [5, 1, 27, 18808], [0, 2, 15, 18800],
    [0, 2, 4, 25776], [3, 1, 23, 27216], [0, 2, 10, 59984], [8, 1, 31, 27432],
    [0, 2, 19, 23232], [0, 2, 7, 43872], [5, 1, 28, 37736], [0, 2, 16, 37600],
    [0, 2, 5, 51552], [4, 1, 24, 54440], [0, 2, 12, 54432], [0, 2, 1, 55888],
    [2, 1, 22, 23208], [0, 2, 9, 22176], [7, 1, 29, 43736], [0, 2, 18, 9680],
    [0, 2, 7, 37584], [5, 1, 26, 51544], [0, 2, 14, 43344], [0, 2, 3, 46240],
    [4, 1, 23, 46416], [0, 2, 10, 44368], [9, 1, 31, 21928], [0, 2, 19, 19360],
    [0, 2, 8, 42416], [6, 1, 28, 21176], [0, 2, 16, 21168], [0, 2, 5, 43312],
    [4, 1, 25, 29864], [0, 2, 12, 27296], [0, 2, 1, 44368], [2, 1, 22, 19880],
    [0, 2, 10, 19296], [6, 1, 29, 42352], [0, 2, 17, 42208], [0, 2, 6, 53856],
    [5, 1, 26, 59696], [0, 2, 13, 54576], [0, 2, 3, 23200], [3, 1, 23, 27472],
    [0, 2, 11, 38608], [11, 1, 31, 19176], [0, 2, 19, 19152], [0, 2, 8, 42192],
    [6, 1, 28, 53848], [0, 2, 15, 53840], [0, 2, 4, 54560], [5, 1, 24, 55968],
    [0, 2, 12, 46496], [0, 2, 1, 22224], [2, 1, 22, 19160], [0, 2, 10, 18864],
    [7, 1, 30, 42168], [0, 2, 17, 42160], [0, 2, 6, 43600], [5, 1, 26, 46376],
    [0, 2, 14, 27936], [0, 2, 2, 44448], [3, 1, 23, 21936], [0, 2, 11, 37744],
    [8, 2, 1, 18808], [0, 2, 19, 18800], [0, 2, 8, 25776], [6, 1, 28, 27216],
    [0, 2, 15, 59984], [0, 2, 4, 27424], [4, 1, 24, 43872], [0, 2, 12, 43744],
    [0, 2, 2, 37600], [3, 1, 21, 51568], [0, 2, 9, 51552], [7, 1, 29, 54440],
    [0, 2, 17, 54432], [0, 2, 5, 55888], [5, 1, 26, 23208], [0, 2, 14, 22176],
    [0, 2, 3, 42704], [4, 1, 23, 21224], [0, 2, 11, 21200], [8, 1, 31, 43352],
    [0, 2, 19, 43344], [0, 2, 7, 46240], [6, 1, 27, 46416], [0, 2, 15, 44368],
    [0, 2, 5, 21920], [4, 1, 24, 42448], [0, 2, 12, 42416], [0, 2, 2, 21168],
    [3, 1, 22, 43320], [0, 2, 9, 26928], [7, 1, 29, 29336], [0, 2, 17, 27296],
    [0, 2, 6, 44368], [5, 1, 26, 19880], [0, 2, 14, 19296], [0, 2, 3, 42352],
    [4, 1, 24, 21104], [0, 2, 10, 53856], [8, 1, 30, 59696], [0, 2, 18, 54560],
    [0, 2, 7, 55968], [6, 1, 27, 27472], [0, 2, 15, 22224], [0, 2, 5, 19168],
    [4, 1, 25, 42216], [0, 2, 12, 42192], [0, 2, 1, 53584], [2, 1, 21, 55592],
    [0, 2, 9, 54560],];

const STEMS = ["甲", "乙", "丙", "丁", "戊", "己", "庚", "辛", "壬", "癸"];
const BRANCHES = ["子", "丑", "寅", "卯", "辰", "巳", "午", "未", "申", "酉", "戌", "亥"];
const ZODIAC = ["鼠", "牛", "虎", "兔", "龙", "蛇", "马", "羊", "猴", "鸡", "狗", "猪"];
const MONTHS = ["正", "二", "三", "四", "五", "六", "七", "八", "九", "十", "冬", "腊"];
const DAYS = [
    "初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
    "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
    "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十",
];
const WEEKDAYS = ["日", "一", "二", "三", "四", "五", "六"];
const TERM_NAMES = [
    "小寒", "大寒", "立春", "雨水", "惊蛰", "春分", "清明", "谷雨",
    "立夏", "小满", "芒种", "夏至", "小暑", "大暑", "立秋", "处暑",
    "白露", "秋分", "寒露", "霜降", "立冬", "小雪", "大雪", "冬至",
];
const TERM_INFO = [
    0, 21208, 42467, 63836, 85337, 107014, 128867, 150921,
    173149, 195551, 218072, 240693, 263343, 285989, 308563, 331033,
    353350, 375494, 397447, 419210, 440795, 462224, 483532, 504758,
];
const DIGITS = ["〇", "一", "二", "三", "四", "五", "六", "七", "八", "九"];

const SOLAR_MONTH_DAYS = [0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334];
const SOLAR_MONTH_DAYS_LEAP = [0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335];

function isLeapYear(year) {
    return (year % 4 === 0 && year % 100 !== 0) || year % 400 === 0;
}

function absoluteDay(year, month, day) {
    const previous = year - 1;
    const months = isLeapYear(year) ? SOLAR_MONTH_DAYS_LEAP : SOLAR_MONTH_DAYS;
    return 365 * previous + Math.floor(previous / 4) - Math.floor(previous / 100) +
        Math.floor(previous / 400) + months[month - 1] + day;
}

const BASE_DAY = absoluteDay(2000, 1, 7);

function bitAnd(a, b) {
    let result = 0;
    let bit = 1;
    while (a > 0 && b > 0) {
        if (a % 2 === 1 && b % 2 === 1) result += bit;
        a = Math.floor(a / 2);
        b = Math.floor(b / 2);
        bit *= 2;
    }
    return result;
}

function yearInfo(year) {
    if (year < BEGIN_YEAR || year >= BEGIN_YEAR + LUNAR_INFO.length) return null;
    return LUNAR_INFO[year - BEGIN_YEAR];
}

function solarDayCount(year, month, day) {
    const months = isLeapYear(year) ? SOLAR_MONTH_DAYS_LEAP : SOLAR_MONTH_DAYS;
    return months[month - 1] + day;
}

function yearText(year) {
    return String(year).split("").map((digit) => DIGITS[Number(digit)]).join("");
}

export function solarTerm(year, month, day) {
    const base = Date.UTC(1900, 0, 6, 2, 5, 0);
    for (let index = 0; index < TERM_INFO.length; ++index) {
        const term = new Date(
            base + 31556925974.7 * (year - 1900) + TERM_INFO[index] * 60000,
        );
        if (term.getUTCMonth() + 1 === month && term.getUTCDate() === day) {
            return TERM_NAMES[index];
        }
    }
    return "";
}

// Converts a Gregorian date to the lunar fields the components format. The
// result is null outside the table's range.
function floorMod(value, modulus) {
    return ((value % modulus) + modulus) % modulus;
}

export function solarToLunar(solarYear, solarMonth, solarDay) {
    let year = solarYear;
    let info = yearInfo(year);
    if (!info) return null;

    const solarDays = solarDayCount(solarYear, solarMonth, solarDay);
    let springDays = solarDayCount(solarYear, info[1], info[2]);
    let lunarDays = solarDays - springDays + 1;
    if (lunarDays <= 0) {
        year -= 1;
        info = yearInfo(year);
        if (!info) return null;
        springDays = solarDayCount(solarYear - 1, info[1], info[2]);
        const previousYearDays = isLeapYear(solarYear - 1) ? 366 : 365;
        lunarDays = solarDays + previousYearDays - springDays + 1;
    }

    let month = 1;
    let mask = 32768;
    const monthMask = info[3];
    while (month <= 13) {
        const days = bitAnd(monthMask, mask) !== 0 ? 30 : 29;
        if (lunarDays <= days) break;
        lunarDays -= days;
        month += 1;
        mask = Math.floor(mask / 2);
    }

    const leapMonth = info[0];
    let leap = false;
    if (leapMonth > 0 && leapMonth < month) {
        month -= 1;
        if (leapMonth === month) leap = true;
    }

    const stem = STEMS[((year - 4) % 60) % 10];
    const branch = BRANCHES[((year - 4) % 60) % 12];
    const zodiac = ZODIAC[((year - 4) % 60) % 12];
    const monthName = MONTHS[month - 1];
    const dayName = DAYS[lunarDays - 1];
    const daysToBase = absoluteDay(solarYear, solarMonth, solarDay) - BASE_DAY;
    const dayStem = STEMS[floorMod(daysToBase, 60) % 10];
    const dayBranch = BRANCHES[floorMod(daysToBase, 60) % 12];
    const weekday = WEEKDAYS[new Date(solarYear, solarMonth - 1, solarDay).getDay()];
    const term = solarTerm(solarYear, solarMonth, solarDay);

    return {
        year,
        month,
        day: lunarDays,
        leap,
        monthName,
        dayName,
        weekday,
        term,
        stem,
        branch,
        zodiac,
        dayStem,
        dayBranch,
        lunarDate_YMD: `${yearText(year)}年${leap ? "闰" : ""}${monthName}月${dayName}`,
        lunarDate_1: `${stem}${branch}年${leap ? "闰" : ""}${monthName}月${dayName}`,
        lunarDate_2: `${zodiac}年${leap ? "闰" : ""}${monthName}月${dayName}`,
        lunarDate_3: `${stem}${branch}年${leap ? "闰" : ""}${monthName}月${dayStem}${dayBranch}日`,
        lunarDate_4: `${stem}${branch}（${zodiac}）年${leap ? "闰" : ""}${monthName}月${dayName}`,
    };
}

// The fields a lunar template can name.
export function templateFields(lunar) {
    return {
        干支年: lunar.stem + lunar.branch,
        生肖: lunar.zodiac,
        农历月: lunar.monthName + "月",
        农历日: lunar.dayName,
        俗称农历月: (lunar.leap ? "闰" : "") +
            (lunar.monthName === "腊" ? "腊月" : lunar.monthName + "月"),
        简记农历日: lunar.dayName.replace(/^二十([一二三四五六七八九])$/, "廿$1"),
        星期: "星期" + lunar.weekday,
        节气: lunar.term,
    };
}

export function formatLunar(lunar, template) {
    const fields = templateFields(lunar);
    return template.replace(/\{([^}]+)\}/g, (_, name) => fields[name] ?? "");
}
