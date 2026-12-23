// SPDX-License-Identifier: GPL-3.0-only
// F4 toggles simplified Chinese, the same trick many rime.lua setups use.

export function create({ engine }) {
    // Taking the context once at creation keeps the handler itself short.
    const context = engine.context;
    return {
        process(key) {
            if (key.repr !== "F4") return "noop";
            const simplified = !context.getOption("simplified");
            context.setOption("simplified", simplified);
            return "accepted";
        },
    };
}
