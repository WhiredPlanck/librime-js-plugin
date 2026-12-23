// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's uuid translator: the configured prefix yields a version 4
// UUID. Math.random is the engine's only source; this is an identifier, not a
// secret.

function hex(value) {
    return value.toString(16).padStart(2, "0");
}

function uuid4() {
    const bytes = Array.from({ length: 16 }, () => Math.floor(Math.random() * 256));
    bytes[6] = (bytes[6] % 16) + 0x40;
    bytes[8] = (bytes[8] % 64) + 0x80;
    const text = bytes.map(hex).join("");
    return `${text.slice(0, 8)}-${text.slice(8, 12)}-${text.slice(12, 16)}-` +
        `${text.slice(16, 20)}-${text.slice(20)}`;
}

export function create({ engine, name }) {
    const section = name.replace(/^\*/, "");
    const trigger = engine.schema.config.getString(section) ?? "uuid";
    return {
        *translate(input) {
            if (input !== trigger) return;
            yield { text: uuid4(), type: "uuid", quality: 100 };
        },
    };
}