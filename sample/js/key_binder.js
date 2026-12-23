// SPDX-License-Identifier: GPL-3.0-only
// Key bindings that can look at the input as well as the key.
//
// rime's own key_binder matches a key to an action, but not "this key while the
// code reads like this". That condition is what sbsrf and Wanxiang add, and it
// is what this does:
//
//   key_binder:
//     tags: [abc]              # only while the code segment carries a tag
//     bindings:
//       - { match: "^[a-z]{1,4}$", accept: "Control+p", send_sequence: "{Up}" }
//       - { accept: "`", send_sequence: "{BackSpace}{Home}{`}{`}{End}" }
//       - { match: "^[a-z]+$", accept: "Control+t",
//           send_sequence: "{option:simplified=toggle}" }
//
// `accept` is one key, written the way rime writes key names; `match` is an
// optional regular expression over the input, anchored by the author as usual;
// `send_sequence` is a key sequence, and an entry written `{option:name=value}`
// flips an option instead of sending a key, with `value` one of true, false or
// toggle.
//
// A key sent from here re-enters the engine's processor chain, this component
// included, so presses it sends are ignored until the sequence is finished.

import { parseKey, parseSequence } from "rime";

const OPTION = /^option:\s*([\w.]+)\s*=\s*(\w+)$/;

// A send_sequence is keys with {option:...} actions in between. The keys follow
// rime's own syntax, so rime parses them; only the option blocks are this
// component's extension.
function readSequence(text) {
    const actions = [];
    let keys = "";

    function flushKeys() {
        if (!keys) return true;
        const parsed = parseSequence(keys);
        if (parsed === null) return false;
        if (parsed.length) actions.push({ keys: parsed });
        keys = "";
        return true;
    }

    for (let at = 0; at < text.length; at += 1) {
        if (text[at] !== "{") {
            keys += text[at];
            continue;
        }
        const close = text.indexOf("}", at + 1);
        if (close < 0) return null;
        const inner = text.slice(at + 1, close);
        at = close;
        const option = OPTION.exec(inner);
        if (option) {
            const value = option[2] === "true" ? true
                : option[2] === "false" ? false
                : option[2] === "toggle" ? "toggle"
                : undefined;
            if (value === undefined || !flushKeys()) return null;
            actions.push({ option: option[1], value });
        } else {
            keys += `{${inner}}`;
        }
    }
    return flushKeys() ? actions : null;
}

// Config scalars come back as numbers or booleans when they look like one; a
// key name or sequence is text either way.
function asText(value) {
    return value === undefined || value === null ? "" : String(value);
}

function readBindings(config) {
    const entries = config.get("key_binder/bindings");
    const bindings = [];
    if (!Array.isArray(entries)) return bindings;
    for (const entry of entries) {
        if (!entry || typeof entry !== "object") continue;
        const sequence = asText(entry.send_sequence);
        if (!sequence) continue;
        const actions = readSequence(sequence);
        if (!actions) continue;
        const accept = asText(entry.accept);
        const key = accept ? parseKey(accept) : null;
        const match = asText(entry.match);
        let pattern = null;
        if (match) {
            try {
                pattern = new RegExp(match);
            } catch {
                console.warn(`key_binder: bad match pattern '${match}'`);
                continue;
            }
        }
        if (!key && !pattern) continue;
        bindings.push({ key, pattern, actions });
    }
    return bindings;
}

export function create({ engine }) {
    const { context, schema } = engine;
    const config = schema.config;
    const configured = config.get("key_binder/tags");
    const tags = Array.isArray(configured) ? configured : ["abc"];
    const bindings = readBindings(config);
    let sending = false;

    // rime reads the options back to decide whether to refresh the menu, so the
    // change has to land before the composition is rebuilt; the highlight is
    // then put back, which is what a reader expects from a switch.
    function setOption(name, value) {
        const segment = context.segment;
        const highlighted = segment ? segment.selectedIndex : null;
        context.setOption(name, value === "toggle" ? !context.getOption(name)
                                                   : value);
        // Rebuilding the menu drops the highlight, so put it back; with no
        // segment there is nothing to rebuild.
        if (highlighted !== null) {
            context.refreshNonConfirmedComposition();
            if (highlighted > 0 && context.hasMenu()) {
                context.highlight(highlighted);
            }
        }
    }

    function enabled() {
        const segment = context.segment;
        return segment !== null && tags.some((tag) => segment.hasTag(tag));
    }

    return {
        process(key) {
            if (sending || !enabled()) return "noop";
            const input = context.input;
            for (const binding of bindings) {
                if (binding.key !== null &&
                    (key.keycode !== binding.key.keycode ||
                     key.modifier !== binding.key.modifier)) {
                    continue;
                }
                if (binding.pattern !== null && !binding.pattern.test(input)) {
                    continue;
                }
                sending = true;
                try {
                    for (const action of binding.actions) {
                        if (action.keys !== undefined) {
                            for (const one of action.keys) {
                                engine.processKey(one.repr);
                            }
                        } else {
                            setOption(action.option, action.value);
                        }
                    }
                } finally {
                    sending = false;
                }
                return "accepted";
            }
            return "noop";
        },
    };
}
