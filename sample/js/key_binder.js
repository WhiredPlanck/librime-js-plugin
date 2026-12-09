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

import { parseKey } from "rime";

const OPTION = /^option:\s*([\w.]+)\s*=\s*(\w+)$/;

// A key sequence is bare characters and {braced names}, as rime writes it.
// An {option:...} block is taken out here, before the rest is sent as keys.
function parseSequence(text) {
    const actions = [];
    let keys = "";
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
            if (value === undefined) return null;
            if (keys) actions.push({ keys });
            keys = "";
            actions.push({ option: option[1], value });
        } else {
            keys += inner;
        }
    }
    if (keys) actions.push({ keys });
    return actions;
}

// Every entry is a map, and a map cannot be read in one call, so read the
// fields this component uses by path.
function readBindings(config) {
    const bindings = [];
    const count = config.getListSize("key_binder/bindings");
    for (let at = 0; at < count; at += 1) {
        const path = `key_binder/bindings/@${at}`;
        const sequence = config.getString(`${path}/send_sequence`);
        if (!sequence) continue;
        const actions = parseSequence(sequence);
        if (!actions) continue;
        const accept = config.getString(`${path}/accept`);
        const key = accept ? parseKey(accept) : null;
        const match = config.getString(`${path}/match`);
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
            if (highlighted > 0 && context.hasMenu) {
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
                            for (const piece of action.keys) {
                                engine.processKey(piece);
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
