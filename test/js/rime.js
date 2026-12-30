// The JavaScript test host for librime-js components.
//
// A component imports `{ ... } from "rime"`. Inside librime that module is the
// native binding. This file implements the same documented surface in plain
// JavaScript, so a test can load a component and drive it without building
// librime. `loader.js` maps the `rime` specifier here.
//
// This is a test double, not a second engine. It has no dictionaries, no
// spelling algebra and no native gears (reverse lookup reads a table the test
// registers), it does not run the processor chain, and it does not implement
// rime's engine policy around selection. The entries it cannot honestly
// provide throw `UnsupportedError`; everything it does provide follows
// doc/js-api.md. The contract tests in test/*_test.cc remain
// the authority for the real plugin, so a component still needs one run inside
// librime before release.
//
// The `__host` export at the bottom is for `harness.js` only. A real component
// must never import it: it does not exist inside librime.

import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { TextDecoder } from "node:util";

const INTERNAL = Symbol("rime.test.host");

// Rime spells the modifier mask this way in rime/key_table.h.
const SHIFT = 1 << 0;
const LOCK = 1 << 1;
const CONTROL = 1 << 2;
const ALT = 1 << 3;
const SUPER = 1 << 26;
const HYPER = 1 << 27;
const META = 1 << 28;
const RELEASE = 1 << 30;

/** rime's modifier bits, with the names a KeyInfo exposes. */
export const KeyModifier = Object.freeze({
    Shift: SHIFT,
    Lock: LOCK,
    Control: CONTROL,
    Alt: ALT,
    Super: SUPER,
    Hyper: HYPER,
    Meta: META,
    Release: RELEASE,
});

// ---------------------------------------------------------------------------
// Process-wide values
// ---------------------------------------------------------------------------

const configuredDataDir = process.env.RIME_JS_TEST_DATA_DIR;
const temporaryDataDir = configuredDataDir ? null : fs.mkdtempSync(path.join(os.tmpdir(), "rime-js-host-"));
export const userDataDir = path.resolve(configuredDataDir ?? temporaryDataDir);
export const sharedDataDir = path.join(userDataDir, "shared");
export const syncDir = path.join(userDataDir, "sync");
export const userId = "test";
export const apiVersion = 2;
export const version = "1.18.0-test";
export const distribution = Object.freeze({ name: "Rime", codeName: "Test", version });

// Mirrors the native reader's contract: installation.yaml is read afresh on
// each call, and missing, invalid or empty values become null. The test host
// only needs the top-level scalar that rime writes, not a general YAML parser.
export function getInstallationId() {
    let text;
    try {
        text = fs.readFileSync(path.join(userDataDir, "installation.yaml"), "utf8");
    } catch {
        return null;
    }
    if (text.startsWith("\uFEFF")) text = text.slice(1);
    for (const line of text.replace(/\r\n?/g, "\n").split("\n")) {
        const match = /^[ \t]*installation_id[ \t]*:(.*)$/.exec(line);
        if (!match) continue;
        const rest = match[1].replace(/^[\t\f\v ]+/, "");
        if (rest.startsWith('"')) {
            let value = "";
            for (let i = 1; i < rest.length; i++) {
                const char = rest[i];
                if (char === "\\" && i + 1 < rest.length) {
                    const escaped = rest[++i];
                    const map = { n: "\n", r: "\r", t: "\t", '"': '"', "\\": "\\" };
                    if (escaped === "u" && /^[0-9a-fA-F]{4}$/.test(rest.slice(i + 1, i + 5))) {
                        value += String.fromCharCode(Number.parseInt(rest.slice(i + 1, i + 5), 16));
                        i += 4;
                    } else if (escaped in map) {
                        value += map[escaped];
                    } else {
                        return null;
                    }
                } else if (char === '"') {
                    const tail = rest.slice(i + 1).trim();
                    if (tail && !tail.startsWith("#")) return null;
                    return value || null;
                } else {
                    value += char;
                }
            }
            return null;
        }
        if (rest.startsWith("'")) {
            let value = "";
            for (let i = 1; i < rest.length; i++) {
                const char = rest[i];
                if (char === "'" && rest[i + 1] === "'") {
                    value += "'";
                    i++;
                } else if (char === "'") {
                    const tail = rest.slice(i + 1).trim();
                    if (tail && !tail.startsWith("#")) return null;
                    return value || null;
                } else {
                    value += char;
                }
            }
            return null;
        }
        const comment = rest.search(/[ \t]#/);
        const value = (comment >= 0 ? rest.slice(0, comment) : rest).trim();
        if (!value || /^[\[\]{}]/.test(value) ||
            /^(?:~|null|Null|NULL)$/.test(value)) return null;
        return value;
    }
    return null;
}

fs.mkdirSync(sharedDataDir, { recursive: true });
fs.mkdirSync(syncDir, { recursive: true });
if (temporaryDataDir) {
    process.on("exit", () => fs.rmSync(temporaryDataDir, { recursive: true, force: true }));
}

class UnsupportedError extends Error {
    constructor(feature, reason) {
        super(`${feature} is not available in the JavaScript test host: ${reason} Run it inside librime, or see doc/testing.md.`);
        this.name = "UnsupportedError";
    }
}

function unsupported(feature, reason) {
    throw new UnsupportedError(feature, reason);
}

function reportError(error) {
    console.error(error?.stack ?? String(error));
}

// Mirrors the binding's IndexArg(): JavaScript ToInt32, then negatives clamp to 0.
function contextIndex(value) {
    const number = Number(value);
    if (!Number.isFinite(number)) return 0;
    const truncated = Math.trunc(number);
    const unsigned = ((truncated % 4294967296) + 4294967296) % 4294967296;
    const signed = unsigned >= 2147483648 ? unsigned - 4294967296 : unsigned;
    return signed < 0 ? 0 : signed;
}

// ---------------------------------------------------------------------------
// Candidate, segment and composition views
// ---------------------------------------------------------------------------

function freezeSpans(spans) {
    if (spans === null) return null;
    return Object.freeze(spans.map((span) => Object.freeze({ start: span.start, end: span.end })));
}

function checkSpan(span) {
    if (!Number.isInteger(span.start) || !Number.isInteger(span.end) || span.start < 0 || span.end < span.start) {
        throw new TypeError("a syllable span needs integer start and end, with start <= end");
    }
    return span;
}

const CANDIDATE_OVERRIDES = new Set(["text", "comment", "preedit", "quality", "type", "start", "end"]);
const CANDIDATE_KINDS = new Set(["sentence", "phrase", "simple", "shadow", "uniquified", "other"]);

function parsePhraseInfo(info) {
    if (info === undefined || info === null) return null;
    if (typeof info !== "object" || Array.isArray(info)) {
        throw new TypeError("candidate phrase metadata needs an object");
    }
    if (info.language !== null && info.language !== undefined && typeof info.language !== "string") {
        throw new TypeError("candidate phrase language must be a string or null");
    }
    const weight = info.weight === undefined ? 0 : info.weight;
    if (typeof weight !== "number") throw new TypeError("candidate phrase weight must be a number");
    const commitCount = info.commitCount === undefined ? 0 : info.commitCount;
    if (!Number.isInteger(commitCount) || commitCount < 0) {
        throw new TypeError("candidate phrase commitCount must be a non-negative integer");
    }
    return Object.freeze({
        language: info.language ?? null,
        weight,
        commitCount,
    });
}

function isIndexBoundary(text, index) {
    for (let at = 0; at < text.length; at += text.codePointAt(at) > 0xffff ? 2 : 1) {
        if (at === index) return true;
    }
    return index === text.length;
}

function readCandidateIndex(name, value, current, input) {
    if (value === undefined) return current;
    if (typeof value !== "number") throw new TypeError(`${name} must be a number`);
    if (!Number.isInteger(value) || value < 0 || value > input.length) {
        throw new TypeError(`${name} must be an integer within the input`);
    }
    if (!isIndexBoundary(input, value)) {
        throw new TypeError(`${name} must be on a character boundary in the input`);
    }
    return value;
}

function clipSyllables(spans, start, end) {
    if (spans === null || spans.length === 0) return null;
    const interior = new Set();
    for (const span of spans) {
        if (span.start > start && span.start < end) interior.add(span.start);
        if (span.end > start && span.end < end) interior.add(span.end);
    }
    const sorted = [...interior].sort((left, right) => left - right);
    const clipped = [];
    let previous = start;
    for (const vertex of sorted) {
        clipped.push({ start: previous, end: vertex });
        previous = vertex;
    }
    clipped.push({ start: previous, end });
    return freezeSpans(clipped);
}

function parseQueryRange(range) {
    if (range === undefined || range === null) return null;
    const span = checkSpan(range);
    return Object.freeze({ start: span.start, end: span.end });
}

function overrideString(name, value) {
    if (typeof value !== "string") {
        throw new TypeError(`${name} must be a string`);
    }
    return value;
}

function validateCandidateOverrides(overrides) {
    for (const name of Object.keys(overrides)) {
        if (CANDIDATE_OVERRIDES.has(name)) continue;
        throw new TypeError(
            `candidate.with() cannot change '${name}'; only text, comment, type, ` +
            "preedit, quality, start and end are overridable",
        );
    }
}

function rewrittenSyllables(base, start, end) {
    if (start === base.start && end === base.end) return base.syllables;
    if (base.hasPhraseSpans) return clipSyllables(base.syllables, start, end);
    return freezeSpans([{ start, end }]);
}

// Host-only access to a segment's menu, so the documented view keeps exactly
// the members doc/js-api.md lists.
const CANDIDATES = Symbol("segment.candidates");
const SELECT = Symbol("segment.select");

class Candidate {
    #fields;

    constructor(token, fields) {
        if (token !== INTERNAL) {
            throw new TypeError("new Candidate() is not available; yield a candidate spec or use candidate.with()");
        }
        this.#fields = fields;
        Object.freeze(this);
    }

    get text() {
        return this.#fields.text;
    }

    get comment() {
        return this.#fields.comment;
    }

    get preedit() {
        return this.#fields.preedit;
    }

    get quality() {
        return this.#fields.quality;
    }

    get type() {
        return this.#fields.type;
    }

    get kind() {
        return this.#fields.kind;
    }

    get phrase() {
        return this.#fields.phraseInfo;
    }

    get source() {
        return this.#fields.source;
    }

    get genuine() {
        return this.#fields.genuine ?? this;
    }

    get start() {
        return this.#fields.start;
    }

    get end() {
        return this.#fields.end;
    }

    get syllables() {
        return this.#fields.syllables;
    }

    get queryRange() {
        return this.#fields.queryRange;
    }

    with(overrides) {
        if (typeof overrides !== "object" || overrides === null) {
            throw new TypeError("candidate.with() needs an object");
        }
        validateCandidateOverrides(overrides);
        const base = this.#fields;
        const input = base.input ?? "";
        const start = readCandidateIndex("start", overrides.start, base.start, input);
        const end = readCandidateIndex("end", overrides.end, base.end, input);
        if (end < start) throw new TypeError("candidate end must not come before its start");
        return new Candidate(INTERNAL, {
            text: overrides.text === undefined
                ? base.text : overrideString("text", overrides.text),
            comment: overrides.comment === undefined
                ? base.comment : overrideString("comment", overrides.comment),
            preedit: overrides.preedit === undefined
                ? base.preedit : overrideString("preedit", overrides.preedit),
            quality: overrides.quality === undefined
                ? base.quality : Number(overrides.quality),
            type: overrides.type === undefined
                ? base.type : overrideString("type", overrides.type),
            source: base.source,
            start,
            end,
            syllables: rewrittenSyllables(base, start, end),
            genuine: base.genuine ?? this,
            input: base.input,
            hasPhraseSpans: base.hasPhraseSpans,
            kind: "shadow",
            phraseInfo: null,
            queryRange: base.queryRange,
        });
    }

    toJSON() {
        const base = this.#fields;
        return {
            text: base.text,
            comment: base.comment,
            preedit: base.preedit,
            quality: base.quality,
            type: base.type,
            start: base.start,
            end: base.end,
        };
    }
}
Object.freeze(Candidate.prototype);

class Segment {
    #start;
    #end;
    #status;
    #candidates;
    #selectedIndex;
    #prompt;
    #tags;

    constructor(token, fields) {
        if (token !== INTERNAL) {
            throw new TypeError("new Segment() is not available; the host owns every instance");
        }
        this.#start = fields.start;
        this.#end = fields.end;
        this.#status = fields.status;
        this.#candidates = fields.candidates;
        this.#selectedIndex = fields.selectedIndex;
        this.#prompt = fields.prompt;
        this.#tags = fields.tags;
    }

    get start() {
        return this.#start;
    }

    get end() {
        return this.#end;
    }

    get length() {
        return this.#end - this.#start;
    }

    get status() {
        return this.#status;
    }

    get selectedIndex() {
        return this.#selectedIndex;
    }

    get selectedCandidate() {
        return this.#candidates[this.#selectedIndex] ?? null;
    }

    get prompt() {
        return this.#prompt;
    }

    get tags() {
        return [...this.#tags];
    }

    hasTag(tag) {
        return this.#tags.includes(tag);
    }

    addTag(tag) {
        if (!this.#tags.includes(tag)) this.#tags.push(tag);
    }

    removeTag(tag) {
        const at = this.#tags.indexOf(tag);
        if (at >= 0) this.#tags.splice(at, 1);
    }

    setPrompt(text) {
        this.#prompt = String(text);
    }

    setStatus(status) {
        if (!["void", "guess", "selected", "confirmed"].includes(status)) {
            throw new TypeError(`unknown segment status: ${status}`);
        }
        this.#status = status;
    }

    getCandidateAt(index) {
        if (!Number.isInteger(index) || index < 0) return null;
        return this.#candidates[index] ?? null;
    }

    get [CANDIDATES]() {
        return this.#candidates;
    }

    [SELECT](index) {
        if (!Number.isInteger(index) || index < 0 || index >= this.#candidates.length) return false;
        this.#selectedIndex = index;
        return true;
    }
}
Object.freeze(Segment.prototype);

class Composition {
    #segments;

    constructor(token, segments) {
        if (token !== INTERNAL) {
            throw new TypeError("new Composition() is not available; the host owns every instance");
        }
        this.#segments = segments;
    }

    get segments() {
        return this.#segments;
    }

    get back() {
        return this.#segments.at(-1) ?? null;
    }

    get empty() {
        return this.#segments.length === 0;
    }

    get currentStart() {
        return this.back?.start ?? 0;
    }

    get currentEnd() {
        return this.back?.end ?? 0;
    }

    get syllables() {
        const vertices = new Set();
        for (const segment of this.#segments) {
            const candidate = segment.selectedCandidate;
            if (candidate) {
                for (const span of candidate.syllables ?? []) {
                    vertices.add(span.start);
                    vertices.add(span.end);
                }
            }
            vertices.add(segment.start);
            vertices.add(segment.end);
        }
        const sorted = [...vertices].sort((a, b) => a - b);
        const spans = [];
        for (let i = 1; i < sorted.length; i++) spans.push({ start: sorted[i - 1], end: sorted[i] });
        return spans;
    }

    hasFinishedComposition() {
        // The plugin builds this from segment statuses because
        // Composition::HasFinishedComposition is not exported on Windows.
        const segments = this.#segments;
        if (segments.length === 0) return false;
        let last = segments.length - 1;
        if (last > 0 && segments[last].start === segments[last].end) last -= 1;
        return segments[last].status === "selected" || segments[last].status === "confirmed";
    }
}
Object.freeze(Composition.prototype);

// ---------------------------------------------------------------------------
// Configuration and engine
// ---------------------------------------------------------------------------

function cloneValue(value) {
    return value === undefined ? undefined : structuredClone(value);
}

function pathParts(path) {
    return String(path).split("/").filter((part) => part.length > 0);
}

function digitsOnly(text) {
    return text.length > 0 && /^\d+$/.test(text);
}

function isNumberText(text) {
    let digits = text;
    if (digits.startsWith("-")) digits = digits.slice(1);
    const dot = digits.indexOf(".");
    if (dot < 0) {
        return digitsOnly(digits) &&
            (digits[0] !== "0" || digits.length === 1);
    }
    const whole = digits.slice(0, dot);
    const fraction = digits.slice(dot + 1);
    return (whole.length === 0 ||
        (digitsOnly(whole) && (whole[0] !== "0" || whole.length === 1))) &&
        digitsOnly(fraction);
}

function scalarValue(value) {
    if (typeof value !== "string") return value;
    if (value.length === 0) return null;
    if (value === "true") return true;
    if (value === "false") return false;
    return isNumberText(value) ? Number(value) : value;
}

function configValue(value) {
    if (Array.isArray(value)) return value.map(configValue);
    if (value !== null && typeof value === "object") {
        const result = {};
        for (const key of Object.keys(value)) {
            Object.defineProperty(result, key, {
                value: configValue(value[key]),
                writable: true,
                enumerable: true,
                configurable: true,
            });
        }
        return result;
    }
    return scalarValue(value);
}

function listIndex(part, allowBare) {
    if (part.startsWith("@")) {
        return digitsOnly(part.slice(1)) ? Number(part.slice(1)) : null;
    }
    return allowBare && digitsOnly(part) ? Number(part) : null;
}

function readConfigRaw(root, path, typed) {
    let node = root;
    for (const part of pathParts(path)) {
        if (Array.isArray(node)) {
            const index = listIndex(part, !typed);
            if (index === null || index >= node.length) return undefined;
            node = node[index];
        } else if (node !== null && typeof node === "object" &&
                   Object.hasOwn(node, part)) {
            node = node[part];
        } else {
            return undefined;
        }
    }
    return node;
}

function defineValue(object, key, value) {
    Object.defineProperty(object, key, {
        value,
        writable: true,
        enumerable: true,
        configurable: true,
    });
}

class Config {
    #root;

    constructor(token, root) {
        if (token !== INTERNAL) {
            throw new TypeError("new Config() is not available; the host owns every instance");
        }
        this.#root = root;
    }

    get(path) {
        const raw = readConfigRaw(this.#root, path, false);
        return raw === undefined ? undefined : configValue(cloneValue(raw));
    }

    set(path, value) {
        const parts = pathParts(path);
        if (parts.length === 0) return false;
        let node = this.#root;
        for (let i = 0; i < parts.length; i++) {
            const part = parts[i];
            const last = i === parts.length - 1;
            if (Array.isArray(node)) {
                const index = listIndex(part, true);
                if (index === null || index > node.length) return false;
                if (last) {
                    node[index] = cloneValue(value);
                    return true;
                }
                if (index === node.length) node.push(null);
                if (node[index] === null || typeof node[index] !== "object") {
                    const next = parts[i + 1];
                    node[index] = next.startsWith("@") ? [] : {};
                }
                node = node[index];
                continue;
            }
            if (node === null || typeof node !== "object") return false;
            if (last) {
                defineValue(node, part, cloneValue(value));
                return true;
            }
            if (!Object.hasOwn(node, part) ||
                node[part] === null || typeof node[part] !== "object") {
                const next = parts[i + 1];
                defineValue(node, part, next.startsWith("@") ? [] : {});
            }
            node = node[part];
        }
        return false;
    }

    getBool(path) {
        const raw = readConfigRaw(this.#root, path, true);
        if (typeof raw === "boolean") return raw;
        if (typeof raw === "string") {
            const lower = raw.toLowerCase();
            if (lower === "true") return true;
            if (lower === "false") return false;
        }
        return undefined;
    }

    getInt(path) {
        const raw = readConfigRaw(this.#root, path, true);
        if (Number.isInteger(raw)) return raw;
        if (typeof raw !== "string" || raw.length === 0) return undefined;
        if (/^0x[0-9a-fA-F]+$/.test(raw)) {
            return Number.parseInt(raw.slice(2), 16);
        }
        if (!/^[+-]?\d+$/.test(raw)) return undefined;
        const value = Number(raw);
        return Number.isSafeInteger(value) ? value : undefined;
    }

    getDouble(path) {
        const raw = readConfigRaw(this.#root, path, true);
        if (typeof raw === "number") return raw;
        if (typeof raw !== "string" || raw.trim().length === 0) return undefined;
        const value = Number(raw);
        return Number.isNaN(value) ? undefined : value;
    }

    getString(path) {
        const raw = readConfigRaw(this.#root, path, true);
        if (typeof raw === "string") return raw;
        if (typeof raw === "number" || typeof raw === "boolean") {
            return String(raw);
        }
        return undefined;
    }

    getListSize(path) {
        const raw = readConfigRaw(this.#root, path, true);
        return Array.isArray(raw) ? raw.length : 0;
    }

    isNull(path) {
        const raw = readConfigRaw(this.#root, path, true);
        return raw === null ||
            (typeof raw === "string" && raw.length === 0);
    }

    isValue(path) {
        const raw = readConfigRaw(this.#root, path, true);
        return raw !== undefined && raw !== null &&
            typeof raw !== "object";
    }

    isList(path) {
        return Array.isArray(readConfigRaw(this.#root, path, true));
    }

    isMap(path) {
        const value = readConfigRaw(this.#root, path, true);
        return value !== undefined && value !== null &&
            typeof value === "object" && !Array.isArray(value);
    }

    setBool(path, value) {
        if (typeof value !== "boolean") return false;
        return this.set(path, value);
    }

    setInt(path, value) {
        if (!Number.isInteger(value)) return false;
        return this.set(path, value);
    }

    setDouble(path, value) {
        if (typeof value !== "number") return false;
        return this.set(path, value);
    }

    setString(path, value) {
        if (typeof value !== "string") return false;
        return this.set(path, value);
    }
}
Object.freeze(Config.prototype);

class Schema {
    #fields;

    constructor(token, fields) {
        if (token !== INTERNAL) {
            throw new TypeError("new Schema() is not available; the host owns every instance");
        }
        this.#fields = fields;
    }

    get schemaId() {
        return this.#fields.schemaId;
    }

    get schemaName() {
        return this.#fields.schemaName;
    }

    get selectKeys() {
        return this.#fields.selectKeys;
    }

    set selectKeys(value) {
        this.#fields.selectKeys = String(value);
    }

    get pageSize() {
        return this.#fields.pageSize;
    }

    get pageDownCycle() {
        return this.#fields.pageDownCycle;
    }

    get config() {
        return this.#fields.config;
    }
}
Object.freeze(Schema.prototype);

class Subscription {
    #detach;
    #active = true;

    constructor(token, detach) {
        if (token !== INTERNAL) {
            throw new TypeError("new Subscription() is not available; context.on() returns one");
        }
        this.#detach = detach;
    }

    off() {
        if (!this.#active) return;
        this.#active = false;
        this.#detach();
    }
}
Object.freeze(Subscription.prototype);

class Context {
    #engine;
    #input = "";
    #caret = 0;
    #segments = [];
    #options = new Map();
    #properties = new Map();
    #history = [];
    #listeners = new Map();
    #scope = null;
    #composition;
    #call = null;
    #emptyRequests = [];

    constructor(token, engine) {
        if (token !== INTERNAL) {
            throw new TypeError("new Context() is not available; engine.context returns one");
        }
        this.#engine = engine;
        this.#composition = new Composition(INTERNAL, this.#segments);
    }

    get input() {
        return this.#input;
    }

    get caretPos() {
        return this.#caret;
    }

    get confirmedPos() {
        let position = 0;
        for (const segment of this.#segments) {
            if (segment.status === "selected" || segment.status === "confirmed") position = segment.end;
        }
        return position;
    }

    get segment() {
        return this.#call?.segment ?? this.#segments.at(-1) ?? null;
    }

    get segments() {
        return this.#segments;
    }

    get composition() {
        return this.#composition;
    }

    get commitHistory() {
        return this.#history.map((record) => ({ ...record }));
    }

    get options() {
        const values = {};
        for (const [name, value] of this.#options) values[name] = value;
        return values;
    }

    get properties() {
        const values = {};
        for (const [name, value] of this.#properties) values[name] = value;
        return values;
    }

    getCommitText() {
        if (this.#options.get("dumb")) return "";
        let text = "";
        let end = 0;
        for (const segment of this.#segments) {
            const candidate = segment.selectedCandidate;
            if (candidate) {
                end = candidate.end;
                text += candidate.text;
            } else {
                end = segment.end;
                if (!segment.hasTag("phony")) text += this.#input.slice(segment.start, segment.end);
            }
        }
        if (this.#input.length > end) text += this.#input.slice(end);
        return text;
    }

    getScriptText() {
        let text = "";
        let start = 0;
        let end = 0;
        for (const segment of this.#segments) {
            const candidate = segment.selectedCandidate;
            end = candidate ? candidate.end : segment.end;
            const preedit = candidate?.preedit ?? "";
            if (preedit) text += preedit.replace("\t", "");
            else if (!segment.hasTag("phony")) text += this.#input.slice(start, end);
            start = end;
        }
        if (this.#input.length > end) text += this.#input.slice(end);
        return text;
    }

    getPreedit() {
        const input = this.#input;
        const caretPos = this.#caret;
        const segments = this.#segments;
        let text = "";
        let caret = null;
        let selStart = 0;
        let selEnd = -1;
        let start = 0;
        let end = 0;
        for (let i = 0; i < segments.length; i++) {
            start = end;
            if (caretPos === start) caret = text.length;
            const segment = segments[i];
            const candidate = segment.selectedCandidate;
            if (i < segments.length - 1) {
                if (candidate) {
                    end = candidate.end;
                    text += candidate.text;
                } else {
                    end = segment.end;
                    if (!segment.hasTag("phony")) text += input.slice(start, end);
                }
                continue;
            }
            selStart = text.length;
            const preedit = candidate?.preedit ?? "";
            if (preedit) {
                end = candidate.end;
                const placeholder = preedit.indexOf("\t");
                if (placeholder >= 0) {
                    text += preedit.slice(0, placeholder);
                    if (caretPos === end && end === input.length) {
                        selEnd = selStart + placeholder;
                        caret = selEnd;
                        text += preedit.slice(placeholder + 1);
                    }
                } else {
                    text += preedit;
                }
            } else {
                end = segment.end;
                text += input.slice(start, end);
            }
        }
        if (end < input.length) {
            text += input.slice(end);
            end = input.length;
        }
        if (caret === null) caret = text.length;
        if (selEnd < 0) selEnd = text.length;
        const prompt = segments.length ? segments.at(-1).prompt : "";
        const cursor = this.#options.get("soft_cursor") ? "\u2038" : "";
        if (cursor || prompt) {
            const inserted = cursor + prompt;
            text = text.slice(0, caret) + inserted + text.slice(caret);
            if (caret < selStart) selStart += inserted.length;
            if (caret < selEnd) selEnd += inserted.length;
        }
        return { text, caretPos: caret, selStart, selEnd };
    }

    getCandidatePreview() {
        const source = this.#input;
        if (this.#segments.length === 0) {
            return { textBeforeSelection: "", selectedText: source, textAfterSelection: "" };
        }
        let active = this.#segments.length - 1;
        while (active > 0 && this.#segments[active].start >= this.#segments[active].end) active -= 1;
        let before = "";
        for (let i = 0; i < active; i++) {
            const segment = this.#segments[i];
            const candidate = segment.selectedCandidate;
            before += candidate ? candidate.text : this.#input.slice(segment.start, segment.end);
        }
        const segment = this.#segments[active];
        const candidate = segment.selectedCandidate;
        let end = segment.end;
        let selected = "";
        if (candidate && candidate.text) {
            selected = candidate.text;
            end = candidate.end;
        }
        if (!selected) selected = this.#input.slice(segment.start, segment.end);
        return {
            textBeforeSelection: before,
            selectedText: selected,
            textAfterSelection: source.length > end ? source.slice(end) : "",
        };
    }

    getSelectedCandidate() {
        return this.#segments.at(-1)?.selectedCandidate?.toJSON() ?? null;
    }

    isComposing() {
        return this.#input.length > 0 || this.#segments.length > 0;
    }

    hasMenu() {
        return this.#segments.length > 0 && this.#segments.at(-1)[CANDIDATES].length > 0;
    }

    commit() {
        if (!this.isComposing()) return false;
        this.#engine._commit(this.getCommitText(), "composition");
        this.#fire("commit");
        this.clear();
        return true;
    }

    pushInput(text) {
        text = String(text);
        this.#input = this.#input.slice(0, this.#caret) + text + this.#input.slice(this.#caret);
        this.#caret += text.length;
        this.#fire("update");
        return true;
    }

    popInput(count = 1) {
        const removed = contextIndex(count);
        if (this.#caret < removed) return false;
        this.#input = this.#input.slice(0, this.#caret - removed) + this.#input.slice(this.#caret);
        this.#caret -= removed;
        this.#fire("update");
        return true;
    }

    deleteInput(count = 1) {
        const removed = contextIndex(count);
        if (this.#caret + removed > this.#input.length) return false;
        this.#input = this.#input.slice(0, this.#caret) + this.#input.slice(this.#caret + removed);
        this.#fire("update");
        return true;
    }

    clear() {
        this.#input = "";
        this.#caret = 0;
        this.#segments.length = 0;
        this.#fire("update");
    }

    select(index) {
        const segment = this.#segments.at(-1);
        if (!segment) return false;
        const count = segment[CANDIDATES].length;
        if (count === 0) return false;
        // rime prepares index + 1 entries and clamps to the last one.
        const at = Math.min(contextIndex(index), count - 1);
        if (!segment[SELECT](at)) return false;
        segment.setStatus("selected");
        this.#fire("select");
        return true;
    }

    highlight(index) {
        const segment = this.#segments.at(-1);
        if (!segment) return false;
        const count = segment[CANDIDATES].length;
        if (count === 0) return false;
        const at = Math.min(contextIndex(index), count - 1);
        if (segment.selectedIndex === at) return false;
        if (!segment[SELECT](at)) return false;
        this.#fire("update");
        return true;
    }

    deleteCandidate(index) {
        const segment = this.#segments.at(-1);
        if (!segment) return false;
        const candidates = segment[CANDIDATES];
        const at = contextIndex(index);
        if (at >= candidates.length) return false;
        candidates.splice(at, 1);
        if (segment.selectedIndex >= candidates.length) {
            segment[SELECT](Math.max(0, candidates.length - 1));
        }
        this.#fire("delete");
        return true;
    }

    confirmCurrentSelection() {
        const segment = this.#segments.at(-1);
        if (!segment) return false;
        segment.setStatus("confirmed");
        this.#fire("select");
        return true;
    }

    deleteCurrentSelection() {
        const segment = this.#segments.at(-1);
        if (!segment) return false;
        return this.deleteCandidate(segment.selectedIndex);
    }

    beginEditing() {
        for (let i = this.#segments.length - 1; i >= 0; i--) {
            const segment = this.#segments[i];
            if (segment.status === "confirmed") return;
            if (segment.status === "selected") {
                segment.addTag("selectedBeforeEditing");
                return;
            }
        }
    }

    clearTransientOptions() {
        for (const name of [...this.#options.keys()]) {
            if (name.startsWith("_")) this.#options.delete(name);
        }
        for (const name of [...this.#properties.keys()]) {
            if (name.startsWith("_")) this.#properties.delete(name);
        }
    }

    getOption(name) {
        return this.#options.get(name) ?? false;
    }

    setOption(name, on) {
        this.#options.set(String(name), Boolean(on));
        this.#fire("optionUpdate", String(name));
    }

    getProperty(name) {
        return this.#properties.get(name) ?? "";
    }

    setProperty(name, value) {
        this.#properties.set(String(name), String(value));
        this.#fire("propertyUpdate", String(name));
    }

    showOnEmpty(tags) {
        const call = this.#call;
        if (call?.kind !== "event" || call.event !== "commit") {
            throw new Error("showOnEmpty is only available in a commit callback");
        }
        if (tags === undefined) {
            tags = [];
        } else if (!Array.isArray(tags) ||
                   tags.some((tag) => typeof tag !== "string" || tag.length === 0)) {
            throw new TypeError("showOnEmpty tags must be an array of non-empty strings");
        }
        this.#emptyRequests.push([...tags]);
    }

    #materializeEmptyRequest() {
        if (this.#emptyRequests.length === 0) return;
        const requests = this.#emptyRequests;
        this.#emptyRequests = [];
        if (this.#input !== "") return;
        if (this.#segments.length > 0) {
            if (this.#segments.length !== 1) return;
            const back = this.#segments[0];
            if (back.start !== 0 || back.end !== 0 || !back.hasTag("placeholder")) return;
            for (const request of requests) {
                for (const tag of request) back.addTag(tag);
            }
            return;
        }
        const tags = new Set(["placeholder"]);
        for (const request of requests) {
            for (const tag of request) tags.add(tag);
        }
        this.#segments.push(makeSegment({
            start: 0,
            end: 0,
            status: "guess",
            tags: [...tags],
        }, "test", this.#input));
    }

    #canRecompose(member) {
        const call = this.#call;
        if (call?.kind === "processor") return;
        if (call?.kind === "event" && call.order === "after" &&
            (call.event === "optionUpdate" || call.event === "propertyUpdate")) {
            return;
        }
        throw new Error(
            `${member} is only available to a processor or an after option/property callback`,
        );
    }

    #canSetInput(member) {
        const call = this.#call;
        if (call?.kind === "processor") return;
        if (call?.kind === "event" && call.order === "after" &&
            call.event === "select") {
            return;
        }
        throw new Error(
            `${member} is only available to a processor or an after-select callback`,
        );
    }

    #requireProcessor(member) {
        if (this.#call?.kind !== "processor") {
            throw new Error(`${member} is only available to a processor`);
        }
    }

    refreshNonConfirmedComposition() {
        this.#canRecompose("refreshNonConfirmedComposition");
        return true;
    }

    clearNonConfirmedComposition() {
        this.#canRecompose("clearNonConfirmedComposition");
        return true;
    }

    setCaretPos(position) {
        this.#requireProcessor("setCaretPos");
        this.#caret = Math.min(this.#input.length, contextIndex(position));
        this.#fire("update");
    }

    setInput(text) {
        this.#canSetInput("setInput");
        this.#input = String(text);
        this.#caret = this.#input.length;
        this.#fire("update");
    }

    abortComposition() {
        this.#requireProcessor("abortComposition");
        this.clear();
        this.#fire("abort");
    }

    clearPreviousSegment() {
        unsupported("context.clearPreviousSegment()", "it rewrites earlier segments and needs the engine's segment lifecycle.");
    }

    reopenPreviousSegment() {
        unsupported("context.reopenPreviousSegment()", "it needs the engine's segment lifecycle.");
    }

    reopenPreviousSelection() {
        unsupported("context.reopenPreviousSelection()", "it needs the engine's segment lifecycle.");
    }

    on(event, callback, options) {
        const known = ["commit", "update", "select", "delete", "abort", "optionUpdate", "propertyUpdate", "unhandledKey"];
        if (!known.includes(event)) throw new TypeError(`unknown event: ${event}`);
        if (typeof callback !== "function") throw new TypeError("context.on() needs a callback");
        if (options !== undefined && options !== null &&
            typeof options !== "object" && typeof options !== "function") {
            throw new TypeError("context.on() options must be an object");
        }
        const order = options?.order ?? "after";
        if (order !== "before" && order !== "after") {
            throw new TypeError("context.on() order must be 'before' or 'after'");
        }
        const listeners = this.#listeners.get(event) ?? { before: new Set(), after: new Set() };
        const entry = { callback, owner: this.#scope ?? null };
        listeners[order].add(entry);
        this.#listeners.set(event, listeners);
        const subscription = new Subscription(INTERNAL, () => {
            this.#listeners.get(event)?.[order].delete(entry);
        });
        if (this.#scope) this.#scope.subscriptions.push(subscription);
        return subscription;
    }

    #fire(event, ...args) {
        const listeners = this.#listeners.get(event);
        for (const order of ["before", "after"]) {
            if (event === "update" && order === "after") {
                this.#materializeEmptyRequest();
            }
            if (!listeners) continue;
            for (const entry of [...listeners[order]]) {
                const previousCall = this.#call;
                const previousScope = this.#scope;
                this.#call = {
                    segment: previousCall?.segment ?? this.#segments.at(-1) ?? null,
                    kind: "event",
                    event,
                    order,
                };
                this.#scope = entry.owner;
                try {
                    entry.callback(...args);
                } catch (error) {
                    reportError(error);
                } finally {
                    this.#call = previousCall;
                    this.#scope = previousScope;
                }
            }
        }
    }

    _notify(event, ...args) {
        this.#fire(event, ...args);
    }

    _enter(segment, kind = "setup") {
        const previous = this.#call;
        this.#call = {
            segment: segment ?? this.#segments.at(-1) ?? null,
            kind,
            event: null,
            order: null,
        };
        return previous;
    }

    _leave(previous) {
        this.#call = previous;
    }

    _scopeFor(component) {
        const previous = this.#scope;
        this.#scope = component;
        return previous;
    }

    _unscope(previous) {
        this.#scope = previous;
    }

    _reset(input, caret) {
        this.#input = input;
        this.#caret = caret;
        this.#segments.length = 0;
        this.#call = null;
    }

    _historyPush(record) {
        this.#history.push(Object.freeze(record));
        if (this.#history.length > 20) this.#history.shift();
    }
}
Object.freeze(Context.prototype);

class Engine {
    #context;
    #shared;
    #schema;
    #schemas;
    #sink = () => {};

    constructor(token, schemas, sink) {
        if (token !== INTERNAL) {
            throw new TypeError("new Engine() is not available; createHost() makes one");
        }
        this.#schemas = schemas;
        this.#schema = schemas.values().next().value;
        this.#context = new Context(INTERNAL, this);
        this.#shared = Object.create(null);
        this.#sink = sink;
    }

    get context() {
        return this.#context;
    }

    get schema() {
        return this.#schema;
    }

    get shared() {
        return this.#shared;
    }

    applySchema(id) {
        const schema = this.#schemas.get(id);
        if (!schema) throw new Error(`unknown schema: ${id}`);
        this.#schema = schema;
    }

    commitText(text) {
        this._commit(String(text), "raw");
    }

    processKey() {
        unsupported("engine.processKey()", "it runs the schema's native processor chain.");
    }

    processor() {
        unsupported("engine.processor()", "it builds a native processor.");
    }

    translator() {
        unsupported("engine.translator()", "it builds a native translator.");
    }

    _commit(text, type) {
        this.#context._historyPush({ type, text });
        this.#sink(text);
    }
}
Object.freeze(Engine.prototype);

// ---------------------------------------------------------------------------
// Persistence facades
// ---------------------------------------------------------------------------

const stores = new Map();

function storeFile(name) {
    if (typeof name !== "string" || name.length === 0 || name === "." || name === ".." || /[/\\]/.test(name)) {
        throw new TypeError("store() takes a plain file name, not a path");
    }
    return path.join(userDataDir, "js-store", `${name}.json`);
}

class Store {
    #file;
    #values;

    constructor(token, name) {
        if (token !== INTERNAL) {
            throw new TypeError("new Store() is not available; store() opens one");
        }
        this.#file = storeFile(name);
        this.#values = new Map();
        this.#load();
    }

    #load() {
        let text;
        try {
            text = fs.readFileSync(this.#file, "utf8");
        } catch (error) {
            if (error.code === "ENOENT") return;
            throw error;
        }
        const document = JSON.parse(text);
        if (document.version !== 1) {
            throw new Error(`unsupported store format ${document.version} in ${this.#file}`);
        }
        for (const [key, value] of Object.entries(document.values)) this.#values.set(key, value);
    }

    #save() {
        fs.mkdirSync(path.dirname(this.#file), { recursive: true });
        const values = Object.create(null);
        for (const [key, value] of this.#values) values[key] = value;
        const text = JSON.stringify({ version: 1, values });
        const temporary = `${this.#file}.${process.pid}.${Math.random().toString(36).slice(2)}.tmp`;
        fs.writeFileSync(temporary, text);
        fs.renameSync(temporary, this.#file);
    }

    get(key) {
        const value = this.#values.get(String(key));
        return value === undefined ? undefined : cloneValue(value);
    }

    set(key, value) {
        const text = JSON.stringify(value);
        if (text === undefined) throw new TypeError("a store value must be representable as JSON");
        this.#values.set(String(key), JSON.parse(text));
        this.#save();
    }

    delete(key) {
        const removed = this.#values.delete(String(key));
        if (removed) this.#save();
        return removed;
    }

    keys() {
        return [...this.#values.keys()].sort();
    }

    entries() {
        const values = Object.create(null);
        for (const [key, value] of this.#values) values[key] = cloneValue(value);
        return values;
    }

    clear() {
        this.#values.clear();
        this.#save();
    }
}
Object.freeze(Store.prototype);

export function store(name) {
    const key = String(name);
    let values = stores.get(key);
    if (!values) {
        values = new Store(INTERNAL, key);
        stores.set(key, values);
    }
    return values;
}

function checkDataSegment(segment, what) {
    if (segment.length === 0 || segment === "." || segment === "..") {
        throw new TypeError(`${what} must be a plain path segment`);
    }
    if (/[/\\\0:]/.test(segment)) {
        throw new TypeError(`${what} must be a plain path segment`);
    }
}

function dataPathParts(name, operation) {
    if (typeof name !== "string" || name.length === 0) {
        throw new TypeError(`${operation} requires a file name`);
    }
    if (name.startsWith("/") || name.startsWith("\\")) {
        throw new Error(`${operation} requires a relative path inside the component data directory`);
    }
    const parts = name.split("/");
    for (const part of parts) {
        if (part.length === 0) throw new Error(`${operation} path must not contain empty components`);
        if (part === ".tmp") throw new Error(`${operation} path uses the reserved .tmp directory`);
        checkDataSegment(part, "file name");
    }
    return parts;
}

function dataPrefix(prefix) {
    if (prefix.length === 0) return "";
    if (prefix.startsWith("/") || prefix.startsWith("\\")) {
        throw new Error("list prefix must be relative");
    }
    const trailing = prefix.endsWith("/");
    const parts = trailing ? prefix.slice(0, -1).split("/") : prefix.split("/");
    for (const part of parts) {
        if (part.length === 0) throw new Error("list prefix must not contain empty components");
        if (part === ".tmp") throw new Error("list prefix uses the reserved .tmp directory");
        checkDataSegment(part, "list prefix");
    }
    return parts.join("/") + (trailing ? "/" : "");
}

const jsDataRoot = path.join(userDataDir, "js-data");

function canonicalOrWeak(target) {
    let current = path.resolve(target);
    const tail = [];
    while (!fs.existsSync(current)) {
        const parent = path.dirname(current);
        if (parent === current) break;
        tail.unshift(path.basename(current));
        current = parent;
    }
    return path.join(fs.realpathSync(current), ...tail);
}

function isWithin(parent, child) {
    const relative = path.relative(parent, child);
    return relative === "" ||
        (relative !== ".." && !relative.startsWith(`..${path.sep}`) &&
         !path.isAbsolute(relative));
}

let nextTemporaryId = 0;

class ComponentData {
    #directory;

    constructor(token, directory) {
        if (token !== INTERNAL) {
            throw new TypeError("new ComponentData() is not available; componentData() opens one");
        }
        this.#directory = directory;
    }

    #canonicalDirectory() {
        const root = canonicalOrWeak(jsDataRoot);
        const expected = path.join(root,
            path.relative(jsDataRoot, this.#directory));
        const directory = canonicalOrWeak(this.#directory);
        if (!isWithin(root, directory) || directory !== expected) {
            throw new Error("component data directory is outside its boundary");
        }
        return directory;
    }

    #resolve(name, operation) {
        const relative = dataPathParts(name, operation);
        const directory = this.#canonicalDirectory();
        const target = path.join(directory, ...relative);
        if (!isWithin(directory, canonicalOrWeak(target))) {
            throw new Error(
                `${operation} path must stay inside the component data directory`,
            );
        }
        return target;
    }

    #write(target, bytes, name) {
        const directory = this.#canonicalDirectory();
        if (!isWithin(directory, canonicalOrWeak(target))) {
            throw new Error("write path must stay inside the component data directory");
        }
        fs.mkdirSync(path.dirname(target), { recursive: true });
        const temporaryDirectory = path.join(directory, ".tmp");
        fs.mkdirSync(temporaryDirectory, { recursive: true });
        if (!isWithin(directory, canonicalOrWeak(temporaryDirectory))) {
            throw new Error("component data temporary directory is outside its boundary");
        }
        const temporary = path.join(
            temporaryDirectory,
            `write-${process.pid}-${Date.now()}-${nextTemporaryId++}`,
        );
        try {
            fs.writeFileSync(temporary, bytes);
            fs.renameSync(temporary, target);
        } catch (error) {
            try {
                fs.unlinkSync(temporary);
            } catch {
                // The temporary file may not exist if opening it failed.
            }
            throw new Error(`cannot write '${name}': ${error.message}`);
        }
    }

    list(prefix = undefined) {
        if (prefix !== undefined && prefix !== null && typeof prefix !== "string") {
            throw new TypeError("list prefix must be a string");
        }
        const wanted = dataPrefix(prefix ?? "");
        const directory = this.#canonicalDirectory();
        let stats;
        try {
            stats = fs.statSync(directory);
        } catch (error) {
            if (error.code === "ENOENT") return [];
            throw error;
        }
        if (!stats.isDirectory()) throw new Error("component data path is not a directory");
        const files = [];
        const walk = (current, relative) => {
            for (const entry of fs.readdirSync(current, { withFileTypes: true })) {
                const entryPath = relative ? `${relative}/${entry.name}` : entry.name;
                if (entryPath === ".tmp" || entryPath.startsWith(".tmp/")) continue;
                if (entry.isSymbolicLink()) continue;
                if (entry.isDirectory()) {
                    walk(path.join(current, entry.name), entryPath);
                } else if (entry.isFile() && (!wanted || entryPath.startsWith(wanted))) {
                    files.push(entryPath);
                }
            }
        };
        walk(directory, "");
        files.sort();
        return files;
    }

    exists(name) {
        const target = this.#resolve(name, "exists");
        try {
            return fs.statSync(target).isFile();
        } catch (error) {
            if (error.code === "ENOENT") return false;
            throw error;
        }
    }

    readText(name) {
        const target = this.#resolve(name, "readText");
        let bytes;
        try {
            if (!fs.statSync(target).isFile()) throw new Error(`'${name}' is not a file`);
            bytes = fs.readFileSync(target);
        } catch (error) {
            if (error.code === "ENOENT") return null;
            throw error;
        }
        try {
            return new TextDecoder("utf-8", { fatal: true }).decode(bytes);
        } catch {
            throw new Error(`'${name}' is not valid UTF-8`);
        }
    }

    writeText(name, text) {
        if (typeof name !== "string" || typeof text !== "string") {
            throw new TypeError("writeText requires a file name and text strings");
        }
        this.#write(this.#resolve(name, "writeText"), Buffer.from(text, "utf8"), name);
    }

    readBytes(name) {
        const target = this.#resolve(name, "readBytes");
        let bytes;
        try {
            if (!fs.statSync(target).isFile()) throw new Error(`'${name}' is not a file`);
            bytes = fs.readFileSync(target);
        } catch (error) {
            if (error.code === "ENOENT") return null;
            throw error;
        }
        return new Uint8Array(bytes);
    }

    writeBytes(name, bytes) {
        if (typeof name !== "string") {
            throw new TypeError("writeBytes requires a file name and bytes");
        }
        let copy;
        if (bytes instanceof Uint8Array) copy = Buffer.from(bytes);
        else if (bytes instanceof ArrayBuffer) copy = Buffer.from(new Uint8Array(bytes));
        else throw new TypeError("writeBytes requires a Uint8Array or ArrayBuffer");
        this.#write(this.#resolve(name, "writeBytes"), copy, name);
    }

    remove(name) {
        const target = this.#resolve(name, "remove");
        try {
            if (!fs.statSync(target).isFile()) throw new Error(`'${name}' is not a file`);
            fs.unlinkSync(target);
            return true;
        } catch (error) {
            if (error.code === "ENOENT") return false;
            throw error;
        }
    }
}
Object.freeze(ComponentData.prototype);

export function componentData(engine, options) {
    if (!(engine instanceof Engine)) {
        throw new TypeError("componentData requires an engine");
    }
    if (!options || typeof options !== "object") {
        throw new TypeError("componentData options must be an object");
    }
    if (typeof options.name !== "string") {
        throw new TypeError("componentData requires a name string");
    }
    checkDataSegment(options.name, "componentData name");
    const scope = options.scope ?? "schema";
    if (scope !== "schema" && scope !== "user") {
        throw new TypeError('componentData scope must be "schema" or "user"');
    }
    let directory;
    if (scope === "schema") {
        const schemaId = engine.schema?.schemaId;
        if (typeof schemaId !== "string") {
            throw new Error("componentData requires an active schema for schema scope");
        }
        checkDataSegment(schemaId, "schema id");
        directory = path.join(jsDataRoot, "schema", schemaId, options.name);
    } else {
        directory = path.join(jsDataRoot, "user", options.name);
    }
    return new ComponentData(INTERNAL, directory);
}

function hostOnly(name) {
    const facade = function () {
        throw new TypeError(`new ${name}() is not available; the host owns every instance`);
    };
    Object.defineProperty(facade, "name", { value: name });
    return facade;
}

class Projection {
    constructor(token) {
        if (token !== INTERNAL) throw new TypeError("new Projection() is not available; projection() returns one");
    }

    apply() {
        unsupported("projection()", "it needs rime's compiled spelling algebra.");
    }
}
Object.freeze(Projection.prototype);

export function projection() {
    unsupported("projection()", "it needs rime's compiled spelling algebra.");
}

class Opencc {
    constructor(token) {
        if (token !== INTERNAL) throw new TypeError("new Opencc() is not available; opencc() returns one");
    }

    convertText() {
        unsupported("opencc()", "it needs OpenCC dictionaries.");
    }

    convertWord() {
        unsupported("opencc()", "it needs OpenCC dictionaries.");
    }

    randomConvertText() {
        unsupported("opencc()", "it needs OpenCC dictionaries.");
    }
}
Object.freeze(Opencc.prototype);

export function opencc() {
    unsupported("opencc()", "it needs OpenCC dictionaries.");
}

export function schema() {
    unsupported("schema()", "it needs rime's deployed schema configs.");
}

export function configFile() {
    unsupported("configFile()", "it needs rime's YAML config parser.");
}

export function parseKey() {
    unsupported("parseKey()", "it needs rime's key table.");
}

export function parseSequence() {
    unsupported("parseSequence()", "it needs rime's key table.");
}

export function dictionary() {
    unsupported("dictionary()", "it needs a compiled table and prism.");
}

export function userDictionary() {
    unsupported("userDictionary()", "it needs rime's user database.");
}

/** Reverse tables registered by the harness, by dictionary name. */
const reverseTables = new Map();

class Reverse {
    #table;

    constructor(token, table) {
        if (token !== INTERNAL) {
            throw new TypeError("new Reverse() is not available; reverse() returns one");
        }
        this.#table = table;
    }

    lookup(text) {
        const code = this.#table.get(String(text));
        return code === undefined ? null : code;
    }

    lookupStems() {
        unsupported("reverse().lookupStems()", "the test host only models reverse lookup.");
    }
}
Object.freeze(Reverse.prototype);

export function reverse(name) {
    const table = reverseTables.get(String(name));
    if (!table) {
        unsupported(
            "reverse()",
            `the test host has no reverse table named '${name}'; register one with createHost({ reverse: ... }).`,
        );
    }
    return new Reverse(INTERNAL, table);
}

function registerReverse(name, table) {
    reverseTables.set(String(name), new Map(Object.entries(table)));
}

export function reverseFile() {
    unsupported("reverseFile()", "it needs a compiled reverse dictionary.");
}

const ConfigFile = hostOnly("ConfigFile");
const Dictionary = hostOnly("Dictionary");
const UserDictionary = hostOnly("UserDictionary");
const Processor = hostOnly("Processor");
const Translator = hostOnly("Translator");

// ---------------------------------------------------------------------------
// Host hooks
// ---------------------------------------------------------------------------

function makeConfig(root) {
    return new Config(INTERNAL, root);
}

function makeSchema({ schemaId = "test", schemaName = "Test", config = {}, selectKeys = "1234567890", pageSize = 5, pageDownCycle = false } = {}) {
    const root = cloneValue(config) ?? {};
    return new Schema(INTERNAL, {
        schemaId,
        schemaName,
        config: makeConfig(root),
        selectKeys,
        pageSize,
        pageDownCycle,
    });
}

function makeCandidate(spec, defaults = {}) {
    if (!spec || typeof spec !== "object") throw new TypeError("a candidate spec needs an object");
    if (typeof spec.text !== "string") throw new TypeError("a candidate spec needs text");
    const start = spec.start ?? defaults.start ?? 0;
    const end = spec.end ?? defaults.end ?? start;
    if (!Number.isInteger(start) || !Number.isInteger(end) || start < 0 || end < start) {
        throw new TypeError("a candidate range needs integer start and end, with start <= end");
    }
    const type = spec.type ?? defaults.type ?? "test";
    let syllables;
    if (spec.syllables === null) syllables = null;
    else if (spec.syllables === undefined) syllables = freezeSpans([{ start, end }]);
    else {
        const spans = spec.syllables.map(checkSpan);
        syllables = spans.length === 0 ? null : freezeSpans(spans);
    }
    const kind = spec.kind === undefined ? "simple" : String(spec.kind);
    if (!CANDIDATE_KINDS.has(kind)) throw new TypeError(`unknown candidate kind: ${kind}`);
    return new Candidate(INTERNAL, {
        text: spec.text,
        comment: spec.comment === undefined ? "" : String(spec.comment),
        preedit: spec.preedit === undefined ? "" : String(spec.preedit),
        quality: spec.quality === undefined ? 0 : Number(spec.quality),
        type: String(type),
        source: String(type),
        start,
        end,
        syllables,
        input: defaults.input ?? "",
        hasPhraseSpans: spec.syllables !== undefined,
        kind,
        phraseInfo: parsePhraseInfo(spec.phrase),
        queryRange: parseQueryRange(spec.queryRange),
    });
}

function makeSegment(spec, type, input = "") {
    const start = spec.start ?? 0;
    const end = spec.end ?? start;
    if (!Number.isInteger(start) || !Number.isInteger(end) || start < 0 || end < start) {
        throw new TypeError("a segment needs integer start and end, with start <= end");
    }
    const status = spec.status ?? "selected";
    if (!["void", "guess", "selected", "confirmed"].includes(status)) {
        throw new TypeError(`unknown segment status: ${status}`);
    }
    const candidates = (spec.candidates ?? []).map((candidate) => makeCandidate(candidate, { start, end, type, input }));
    const selectedIndex = spec.selectedIndex ?? 0;
    if (!Number.isInteger(selectedIndex) || selectedIndex < 0) {
        throw new TypeError("selectedIndex must be a non-negative integer");
    }
    return new Segment(INTERNAL, {
        start,
        end,
        status,
        candidates,
        selectedIndex,
        prompt: spec.prompt === undefined ? "" : String(spec.prompt),
        tags: (spec.tags ?? []).map(String),
    });
}

function makeEngine({ schemas = null, schemaId = "test", config = {}, schemaName = "Test", sink = () => {} } = {}) {
    const named = new Map();
    if (schemas && Object.keys(schemas).length > 0) {
        for (const [id, options] of Object.entries(schemas)) named.set(id, makeSchema({ schemaId: id, ...options }));
    } else {
        const schema = makeSchema({ schemaId, schemaName, config });
        named.set(schema.schemaId, schema);
    }
    const engine = new Engine(INTERNAL, named, sink);
    const wanted = named.get(schemaId);
    if (wanted) engine.applySchema(schemaId);
    return engine;
}

export {
    Candidate,
    Segment,
    Composition,
    Context,
    Config,
    ConfigFile,
    Schema,
    Engine,
    Subscription,
    Store,
    ComponentData,
    Projection,
    Opencc,
    Dictionary,
    UserDictionary,
    Reverse,
    Processor,
    Translator,
};

export const __host = Object.freeze({
    makeEngine,
    makeCandidate,
    makeSegment,
    registerReverse,
    keyMasks: Object.freeze({
        SHIFT,
        LOCK,
        CONTROL,
        ALT,
        SUPER,
        HYPER,
        META,
        RELEASE,
    }),
});
