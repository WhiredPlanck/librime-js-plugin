// SPDX-License-Identifier: GPL-3.0-only
// Port of the keypad half of Wanxiang's super_processor: the numeric keypad
// selects a candidate on the current page, while the digit row keeps going to
// the speller. Rime's selector already handles the digit row, so the keypad
// keycodes are the part worth keeping.
//
// The original's letter map (q/w/e/... selects 1..10) is the same idea with a
// different table; a schema that wants letter selection can swap the map.
//
// `0` selects the tenth candidate. The size of a page is
// `keypad_select/page_size`, default 5, as in the original.

const KEYPAD = new Map([
    [0xffb1, 1],
    [0xffb2, 2],
    [0xffb3, 3],
    [0xffb4, 4],
    [0xffb5, 5],
    [0xffb6, 6],
    [0xffb7, 7],
    [0xffb8, 8],
    [0xffb9, 9],
    [0xffb0, 10],
]);

export function create({ engine }) {
    const context = engine.context;
    const config = engine.schema.config;
    const pageSize = config.getInt("keypad_select/page_size") ?? 5;

    return {
        process(key) {
            if (key.release || key.ctrl || key.alt || key.shift || key.super) return "noop";
            const number = KEYPAD.get(key.keycode);
            if (number === undefined || number > pageSize) return "noop";
            if (!context.hasMenu()) return "noop";
            const segment = context.composition.back;
            const pageStart = Math.floor(segment.selectedIndex / pageSize) * pageSize;
            return context.select(pageStart + number - 1) ? "accepted" : "noop";
        },
    };
}
