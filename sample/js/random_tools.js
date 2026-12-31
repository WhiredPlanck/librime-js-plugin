// SPDX-License-Identifier: GPL-3.0-only
// Port of Wanxiang's random tools: UUID v4/v7, ULID and passwords. UUIDs and
// ULIDs are identifiers and use Math.random, not a secrecy source. Passwords
// require the system random device (/dev/urandom); when it is unavailable,
// password candidates are omitted instead of falling back to Math.random.

import * as std from "std";

const DEFAULT_LENGTHS = [6, 8, 10, 16];
const DEFAULT_UPPER = "ABCDEFGHJKLMNPQRSTUVWXYZ";
const DEFAULT_LOWER = "abcdefghijkmnopqrstuvwxyz";
const DEFAULT_DIGIT = "23456789";
const DEFAULT_SPECIAL = "!@#$%^&*_-+";
const ULID_ALPHABET = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
const UINT32_RANGE = 0x100000000;

function hex(value) {
    return value.toString(16).padStart(2, "0");
}

function formatUuid(bytes) {
    const text = bytes.map(hex).join("");
    return `${text.slice(0, 8)}-${text.slice(8, 12)}-${text.slice(12, 16)}-` +
        `${text.slice(16, 20)}-${text.slice(20)}`;
}

function identifierBytes(count) {
    return Array.from({ length: count }, () =>
        Math.floor(Math.random() * 256));
}

function uuid4() {
    const bytes = identifierBytes(16);
    bytes[6] = (bytes[6] % 16) + 0x40;
    bytes[8] = (bytes[8] % 64) + 0x80;
    return formatUuid(bytes);
}

function uuid7() {
    const bytes = identifierBytes(16);
    let timestamp = Date.now();
    for (let i = 5; i >= 0; --i) {
        bytes[i] = timestamp % 256;
        timestamp = Math.floor(timestamp / 256);
    }
    bytes[6] = (bytes[6] % 16) + 0x70;
    bytes[8] = (bytes[8] % 64) + 0x80;
    return formatUuid(bytes);
}

function base32(value, length) {
    let text = "";
    for (let i = length - 1; i >= 0; --i) {
        text = ULID_ALPHABET[value % 32] + text;
        value = Math.floor(value / 32);
    }
    return text;
}

function ulid() {
    let text = base32(Date.now(), 10);
    for (let i = 0; i < 16; ++i) {
        text += ULID_ALPHABET[Math.floor(Math.random() * ULID_ALPHABET.length)];
    }
    return text;
}

// Reads /dev/urandom in 1 KiB batches and uses rejection sampling so modulo
// bias cannot favor low character indexes.
function openSystemRandom() {
    const file = std.open("/dev/urandom", "rb");
    if (!file) return null;
    const words = new Uint32Array(256);
    let cursor = words.length;
    return {
        next(limit) {
            if (!Number.isInteger(limit) || limit < 1 || limit > UINT32_RANGE) {
                throw new RangeError(`invalid random limit: ${limit}`);
            }
            const bound = UINT32_RANGE - (UINT32_RANGE % limit);
            for (;;) {
                if (cursor === words.length) {
                    if (file.read(words.buffer) !== words.byteLength) {
                        throw new Error("system random source read failed");
                    }
                    cursor = 0;
                }
                const word = words[cursor++];
                if (word < bound) return word % limit;
            }
        },
        close() {
            words.fill(0);
            file.close();
        },
    };
}

function pick(text, rng) {
    return text ? text[rng.next(text.length)] : "";
}

function shuffle(text, rng) {
    const chars = Array.from(text);
    for (let i = chars.length - 1; i > 0; --i) {
        const j = rng.next(i + 1);
        [chars[i], chars[j]] = [chars[j], chars[i]];
    }
    return chars.join("");
}

function password(length, special, chars, rng) {
    const required = [chars.upper, chars.lower, chars.digit];
    if (special) required.push(chars.special);
    let text = "";
    for (const group of required) {
        if (text.length < length) text += pick(group, rng);
    }
    let pool = chars.upper + chars.lower + chars.digit;
    if (special) pool += chars.special;
    if (!pool) return null;
    while (text.length < length) text += pick(pool, rng);
    return shuffle(text, rng);
}

function configString(config, path, fallback, allowEmpty) {
    const value = config.getString(path);
    if (value === undefined) return fallback;
    if (value === "" && !allowEmpty) return fallback;
    return value;
}

function lengths(text) {
    if (!text) return DEFAULT_LENGTHS;
    const seen = new Set();
    const result = [];
    for (const token of text.split(/[,\s]+/)) {
        const value = Math.floor(Number(token));
        if (Number.isFinite(value) && value >= 1 && value <= 256 &&
            !seen.has(value)) {
            seen.add(value);
            result.push(value);
        }
    }
    return result.length ? result : DEFAULT_LENGTHS;
}

function passwords(sizes, special, chars) {
    let rng;
    try {
        rng = openSystemRandom();
        if (!rng) return null;
        return sizes.map((size) => password(size, special, chars, rng));
    } catch (error) {
        const message = error instanceof Error ? error.message : String(error);
        console.warn(`random_tools: ${message}`);
        return null;
    } finally {
        if (rng) rng.close();
    }
}

export function create({ engine }) {
    const config = engine.schema.config;
    const codes = {
        uuid: configString(config, "random_tools/uuid", "/uuid", false),
        uuid7: configString(config, "random_tools/uuid7", "/uuidq", false),
        ulid: configString(config, "random_tools/ulid", "/ulid", false),
        password: configString(config, "random_tools/password", "/mima", false),
        special: configString(
            config, "random_tools/password_special", "/mimas", false),
    };
    const sizes = lengths(config.getString("random_tools/password_lengths"));
    const chars = {
        upper: configString(
            config, "random_tools/chars/upper", DEFAULT_UPPER, true),
        lower: configString(
            config, "random_tools/chars/lower", DEFAULT_LOWER, true),
        digit: configString(
            config, "random_tools/chars/digit", DEFAULT_DIGIT, true),
        special: configString(
            config, "random_tools/chars/special", DEFAULT_SPECIAL, true),
    };

    const candidate = (text, comment, quality) =>
        text ? { text, comment, type: "", quality } : null;

    return {
        *translate(input) {
            if (input === codes.uuid || input === codes.uuid7) {
                const value = input === codes.uuid ? uuid4() : uuid7();
                const label = input === codes.uuid ? "UUID v4" : "UUID v7";
                yield candidate(value, `〔${label}〕`, 120);
                yield candidate(value.toUpperCase(), `〔${label} · 大写〕`, 110);
                yield candidate(value.replace(/-/g, ""), `〔${label} · 紧凑〕`, 100);
                return;
            }
            if (input === codes.ulid) {
                yield candidate(ulid(), "〔ULID〕", 120);
                return;
            }
            if (input === codes.password || input === codes.special) {
                const special = input === codes.special;
                const values = passwords(sizes, special, chars);
                if (!values) return;
                for (let index = 0; index < sizes.length; ++index) {
                    const value = values[index];
                    if (!value) continue;
                    const label = special ? "含符号" : "字母数字";
                    yield candidate(
                        value,
                        `〔${sizes[index]} 位 · ${label}〕`,
                        120 - index,
                    );
                }
            }
        },
    };
}
