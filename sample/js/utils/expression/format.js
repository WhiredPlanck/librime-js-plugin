// Display formatting for expression results. Strings are unquoted at the top
// level and quoted when nested; output is capped deterministically.

const MAX_FORMAT_LENGTH = 4096;
const MAX_FORMAT_DEPTH = 32;
const IDENTIFIER = /^[A-Za-z_$][A-Za-z0-9_$]*$/;

function createWriter(limit) {
    let text = "";
    let full = false;
    return {
        get full() {
            return full;
        },
        write(part) {
            if (full || !part) return;
            if (text.length + part.length <= limit) {
                text += part;
                return;
            }
            const room = Math.max(0, limit - 1 - text.length);
            text += part.slice(0, room);
            full = true;
        },
        finish() {
            return full ? `${text.slice(0, limit - 1)}…` : text;
        },
    };
}

function formatKey(key) {
    return IDENTIFIER.test(key) ? key : JSON.stringify(key);
}

function formatInto(value, writer, seen, depth, topLevel) {
    if (writer.full) return;
    if (typeof value === "string") {
        writer.write(topLevel ? value : JSON.stringify(value));
        return;
    }
    if (value === null || value === undefined ||
        typeof value === "boolean" || typeof value === "number") {
        writer.write(String(value));
        return;
    }
    if (typeof value === "function") {
        writer.write("[Function]");
        return;
    }
    if (Array.isArray(value)) {
        if (depth >= MAX_FORMAT_DEPTH) {
            writer.write("[Array]");
            return;
        }
        if (seen.has(value)) {
            writer.write("[Circular]");
            return;
        }
        seen.add(value);
        writer.write("[");
        for (let index = 0; index < value.length && !writer.full; ++index) {
            if (index > 0) writer.write(", ");
            formatInto(value[index], writer, seen, depth + 1, false);
        }
        writer.write("]");
        seen.delete(value);
        return;
    }
    if (typeof value === "object") {
        if (depth >= MAX_FORMAT_DEPTH) {
            writer.write("[Object]");
            return;
        }
        if (seen.has(value)) {
            writer.write("[Circular]");
            return;
        }
        seen.add(value);
        const keys = Object.keys(value);
        if (keys.length === 0) {
            writer.write("{}");
        } else {
            writer.write("{ ");
            for (let index = 0; index < keys.length && !writer.full; ++index) {
                if (index > 0) writer.write(", ");
                const key = keys[index];
                writer.write(`${formatKey(key)}: `);
                formatInto(value[key], writer, seen, depth + 1, false);
            }
            writer.write(" }");
        }
        seen.delete(value);
        return;
    }
    writer.write(String(value));
}

export function formatValue(value) {
    const writer = createWriter(MAX_FORMAT_LENGTH);
    formatInto(value, writer, new Set(), 0, true);
    return writer.finish();
}
