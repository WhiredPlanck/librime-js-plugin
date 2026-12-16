// Test harness for librime-js components.
//
// `createHost()` builds a mock engine, and the loaders call a component's
// `create()` with the same info the plugin passes. The harness then drives the
// handlers the way the plugin would, so a test asserts on plain arrays and
// strings. It never runs rime's processor chain or menus.
//
//     import { createHost } from "./harness.js";
//     import * as sample from "../../sample/js/date_translator.js";
//
//     const host = createHost({ config: { "date_translator/prefix": "date" } });
//     const translator = host.translator(sample);
//     const candidates = translator.query("date");

import { Candidate, __host } from "./rime.js";

// X11 keysyms, the values rime's key table uses.
const NAMED_KEYS = new Map([
    ["space", 0x20],
    ["Return", 0xff0d],
    ["Escape", 0xff1b],
    ["BackSpace", 0xff08],
    ["Tab", 0xff09],
    ["Delete", 0xffff],
    ["Home", 0xff50],
    ["End", 0xff57],
    ["Page_Up", 0xff55],
    ["Page_Down", 0xff56],
    ["Up", 0xff52],
    ["Down", 0xff54],
    ["Left", 0xff51],
    ["Right", 0xff53],
    ["grave", 0x60],
    ["minus", 0x2d],
    ["equal", 0x3d],
    ["bracketleft", 0x5b],
    ["bracketright", 0x5d],
    ["backslash", 0x5c],
    ["semicolon", 0x3b],
    ["apostrophe", 0x27],
    ["comma", 0x2c],
    ["period", 0x2e],
    ["slash", 0x2f],
]);
for (let i = 1; i <= 12; i++) NAMED_KEYS.set(`F${i}`, 0xffbd + i);
for (let i = 0; i <= 9; i++) NAMED_KEYS.set(`KP_${i}`, 0xffb0 + i);

const MASKS = __host.keyMasks;
const MODIFIERS = new Map([
    ["Shift", MASKS.SHIFT],
    ["Control", MASKS.CONTROL],
    ["Ctrl", MASKS.CONTROL],
    ["Alt", MASKS.ALT],
    ["Super", MASKS.SUPER],
    ["Caps", MASKS.LOCK],
    ["Lock", MASKS.LOCK],
    ["Release", MASKS.RELEASE],
]);

/** A KeyInfo for `repr`, e.g. `key("Control+d")` or `key("space")`. */
export function key(repr, { release = false } = {}) {
    if (typeof repr !== "string" || repr.length === 0) throw new TypeError("key() needs a key name");
    const parts = repr.split("+");
    const name = parts.pop();
    let modifier = release ? MASKS.RELEASE : 0;
    for (const part of parts) {
        const mask = MODIFIERS.get(part);
        if (mask === undefined) throw new TypeError(`unknown modifier in ${repr}: ${part}`);
        modifier |= mask;
    }
    let keycode = NAMED_KEYS.get(name);
    if (keycode === undefined) {
        const characters = [...name];
        if (characters.length !== 1) throw new TypeError(`unknown key name in ${repr}: ${name}`);
        keycode = characters[0].codePointAt(0);
    }
    return Object.freeze({
        repr,
        keycode,
        modifier,
        shift: (modifier & MASKS.SHIFT) !== 0,
        ctrl: (modifier & MASKS.CONTROL) !== 0,
        alt: (modifier & MASKS.ALT) !== 0,
        caps: (modifier & MASKS.LOCK) !== 0,
        super: (modifier & MASKS.SUPER) !== 0,
        release: (modifier & MASKS.RELEASE) !== 0,
    });
}

function materialize(output, defaults) {
    if (output instanceof Candidate) return output;
    if (typeof output === "string") return __host.makeCandidate({ text: output }, defaults);
    if (output && typeof output === "object") return __host.makeCandidate(output, defaults);
    throw new TypeError("a translation yields a string, a candidate spec, or a candidate view");
}

function candidatesOf(translation, defaults) {
    return [...translation].map((candidate) => materialize(candidate, defaults));
}

function makeComponent(host, module, info) {
    const state = { subscriptions: [] };
    const context = host.engine.context;
    const previous = context._scopeFor(state);
    let handlers;
    try {
        handlers = typeof module.create === "function" ? module.create(info) : module;
    } finally {
        context._unscope(previous);
    }
    if (!handlers || typeof handlers !== "object") throw new TypeError("create() must return an object");
    return {
        info,
        handlers,
        dispose() {
            const dispose = handlers.dispose ?? handlers[Symbol.dispose];
            try {
                dispose?.call(handlers);
            } finally {
                for (const subscription of state.subscriptions) subscription.off();
                state.subscriptions.length = 0;
            }
        },
    };
}

/** Creates a mock engine plus the helpers a test needs to drive a component. */
export function createHost(options = {}) {
    for (const [name, table] of Object.entries(options.reverse ?? {})) __host.registerReverse(name, table);
    const committed = [];
    const engine = __host.makeEngine({ ...options, sink: (text) => committed.push(text) });
    const context = engine.context;

    const host = {
        engine,
        committed,
        get context() {
            return engine.context;
        },

        /** Replaces the composition: `{ input, caret, segments }`. */
        compose({ input = "", caret = input.length, segments = [] } = {}) {
            context._reset(input, caret);
            for (const segment of segments) host.addSegment(segment);
            return host;
        },

        addSegment(spec) {
            const segment = __host.makeSegment(spec, "test");
            context.segments.push(segment);
            return segment;
        },

        /** Fires the update notifier, as the engine does after a recompute. */
        update() {
            context._notify("update");
        },

        /** A translator handler loaded from `module`. */
        translator(module, { name = "translator", namespace = name, role = null } = {}) {
            const info = Object.freeze({ engine, name, namespace, kind: "translator", role });
            const component = makeComponent(host, module, info);
            return {
                ...component,
                query(input, segment = null, limit = 0) {
                    const range = segment ?? context.segments.at(-1) ?? __host.makeSegment({ start: 0, end: input.length }, "test");
                    const previous = context._enter(range);
                    let output;
                    try {
                        output = component.handlers.translate?.(input, range) ?? [];
                    } finally {
                        context._leave(previous);
                    }
                    const defaults = { type: name, start: range.start, end: range.end };
                    const results = [];
                    for (const candidate of output) {
                        results.push(materialize(candidate, defaults));
                        if (limit > 0 && results.length >= limit) break;
                    }
                    return results;
                },
            };
        },

        /** A filter handler loaded from `module`; `apply()` returns an array. */
        filter(module, { name = "filter", namespace = name, role = null } = {}) {
            const info = Object.freeze({ engine, name, namespace, kind: "filter", role });
            const component = makeComponent(host, module, info);
            return {
                ...component,
                apply(translation, segment = null) {
                    const range = segment ?? context.segments.at(-1) ?? __host.makeSegment({ start: 0, end: context.input.length }, "test");
                    const defaults = { type: name, start: range.start, end: range.end };
                    const upstream = candidatesOf(translation, defaults);
                    if (typeof component.handlers.tagsMatch === "function" && !component.handlers.tagsMatch(range)) {
                        return upstream;
                    }
                    if (typeof component.handlers.filter !== "function") return upstream;
                    const previous = context._enter(range);
                    let output;
                    try {
                        output = component.handlers.filter(upstream) ?? [];
                    } finally {
                        context._leave(previous);
                    }
                    return [...output].map((candidate) => materialize(candidate, defaults));
                },
            };
        },

        /** A processor handler loaded from `module`; `process()` takes a repr or a KeyInfo. */
        processor(module, { name = "processor", namespace = name, role = null } = {}) {
            const info = Object.freeze({ engine, name, namespace, kind: "processor", role });
            const component = makeComponent(host, module, info);
            return {
                ...component,
                process(input, options) {
                    const event = typeof input === "string" ? key(input, options) : input;
                    if (!event || typeof event !== "object") throw new TypeError("process() needs a key");
                    const previous = context._enter(null);
                    let result;
                    try {
                        result = component.handlers.process?.(event) ?? "noop";
                    } finally {
                        context._leave(previous);
                    }
                    if (!["accepted", "rejected", "noop"].includes(result)) {
                        throw new TypeError(`process() returned ${result}; expected accepted, rejected or noop`);
                    }
                    return result;
                },
            };
        },

        /** A segmentor handler loaded from `module`. */
        segmentor(module, { name = "segmentor", namespace = name, role = null } = {}) {
            const info = Object.freeze({ engine, name, namespace, kind: "segmentor", role });
            const component = makeComponent(host, module, info);
            return {
                ...component,
                segment() {
                    const segmentation = {
                        input: context.input,
                        segments: context.segments,
                        segment: context.segment,
                        currentStart: context.composition.currentStart,
                        currentEnd: context.composition.currentEnd,
                    };
                    return component.handlers.segment?.(segmentation) ?? undefined;
                },
            };
        },

        key,
    };

    return host;
}
