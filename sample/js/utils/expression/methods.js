// Built-in namespaces, conversions and safe methods for expression values.
// Only explicitly listed JavaScript names are exposed.

import { limitError } from "./errors.js";
import {
    CallableValue,
    ExpressionArray,
    ExpressionObject,
    NamespaceValue,
    assertSafeKey,
    callValue,
    checkArrayLength,
    checkStringLength,
    isCallable,
    isPrimitive,
    propertyKey,
    typeName,
} from "./values.js";

const MATH_CONSTANTS = [
    "E", "LN2", "LN10", "LOG2E", "LOG10E", "PI", "SQRT1_2", "SQRT2",
];
const MATH_FUNCTIONS = [
    "abs", "acos", "acosh", "asin", "asinh", "atan", "atan2", "atanh",
    "cbrt", "ceil", "clz32", "cos", "cosh", "exp", "expm1", "floor",
    "fround", "hypot", "imul", "log", "log10", "log1p", "log2", "max",
    "min", "pow", "random", "round", "sign", "sin", "sinh", "sqrt",
    "tan", "tanh", "trunc",
];
const NUMBER_CONSTANTS = [
    "EPSILON", "MAX_SAFE_INTEGER", "MAX_VALUE", "MIN_SAFE_INTEGER",
    "MIN_VALUE", "NaN", "NEGATIVE_INFINITY", "POSITIVE_INFINITY",
];
const NUMBER_PREDICATES = [
    "isFinite", "isInteger", "isNaN", "isSafeInteger",
];
const NUMBER_PARSERS = ["parseFloat", "parseInt"];

const ARRAY_METHODS = new Set([
    "at", "concat", "every", "filter", "find", "findIndex", "flat",
    "includes", "indexOf", "join", "lastIndexOf", "map", "reduce",
    "reduceRight", "slice", "some",
]);
const STRING_METHODS = new Set([
    "at", "charAt", "charCodeAt", "codePointAt", "concat", "endsWith",
    "includes", "indexOf", "lastIndexOf", "padEnd", "padStart", "repeat",
    "replace", "replaceAll", "slice", "split", "startsWith", "substring",
    "toLowerCase", "toUpperCase", "trim", "trimEnd", "trimStart",
]);
const ARRAY_INDEX = /^(?:0|[1-9][0-9]*)$/;

function rejectNonPrimitiveArgs(args, label) {
    for (const arg of args) {
        if (!isPrimitive(arg)) {
            throw new TypeError(
                `${label} does not accept ${typeName(arg)} values`);
        }
    }
}

function primitiveToNumber(value, label) {
    if (!isPrimitive(value)) {
        throw new TypeError(`${label} must be a primitive value`);
    }
    return Number(value);
}

function primitiveToString(value, label) {
    if (!isPrimitive(value)) {
        throw new TypeError(`${label} must be a primitive value`);
    }
    return String(value);
}

function requireCallable(value, label) {
    if (!isCallable(value)) {
        throw new TypeError(`${label} must be a function`);
    }
    return value;
}

function requireArray(value, label) {
    if (!(value instanceof ExpressionArray)) {
        throw new TypeError(`${label} must be an array`);
    }
    return value;
}

function toIntegerOrInfinity(value, fallback) {
    if (value === undefined) return fallback;
    const number = primitiveToNumber(value, "index");
    if (Number.isNaN(number)) return 0;
    if (number === 0) return 0;
    if (!Number.isFinite(number)) return number;
    return Math.trunc(number);
}

function clampIndex(value, length, fallback) {
    const integer = toIntegerOrInfinity(value, fallback);
    if (integer === Infinity) return length;
    if (integer === -Infinity) return 0;
    if (integer < 0) return Math.max(length + integer, 0);
    return Math.min(integer, length);
}

function createMathNamespace() {
    const members = new Map();
    for (const name of MATH_CONSTANTS) members.set(name, Math[name]);
    for (const name of MATH_FUNCTIONS) {
        members.set(name, new CallableValue((args) => {
            rejectNonPrimitiveArgs(args, `Math.${name}`);
            return Math[name](...args);
        }));
    }
    return new NamespaceValue(members);
}

function numberCall(args) {
    if (args.length === 0) return 0;
    if (!isPrimitive(args[0])) {
        throw new TypeError("Number() only accepts primitive values");
    }
    return Number(args[0]);
}

function createNumberNamespace() {
    const members = new Map();
    for (const name of NUMBER_CONSTANTS) members.set(name, Number[name]);
    for (const name of NUMBER_PREDICATES) {
        members.set(name, new CallableValue((args) => Number[name](args[0])));
    }
    for (const name of NUMBER_PARSERS) {
        members.set(name, new CallableValue((args) => {
            rejectNonPrimitiveArgs(args, `Number.${name}`);
            return Number[name](...args);
        }));
    }
    return new NamespaceValue(members, numberCall);
}

function stringCall(args, state) {
    if (args.length === 0) return "";
    if (!isPrimitive(args[0])) {
        throw new TypeError("String() only accepts primitive values");
    }
    return checkStringLength(String(args[0]), state.limits);
}

function booleanCall(args) {
    return args.length > 0 && Boolean(args[0]);
}

function collectionKeys(value, state) {
    const keys = [];
    const limits = state.limits;
    if (value instanceof ExpressionObject) {
        for (const key of value.properties.keys()) {
            state.tick();
            checkArrayLength(keys.length + 1, limits);
            keys.push(key);
        }
        return keys;
    }
    if (value instanceof ExpressionArray) {
        checkArrayLength(value.items.length, limits);
        for (let index = 0; index < value.items.length; ++index) {
            state.tick();
            keys.push(String(index));
        }
        return keys;
    }
    throw new TypeError("Object helpers require an object or array");
}

function collectionValue(value, key) {
    if (value instanceof ExpressionObject) return value.properties.get(key);
    return value.items[Number(key)];
}

function collectionResult(target, keys, state, entries) {
    checkArrayLength(keys.length, state.limits);
    const result = [];
    for (const key of keys) {
        state.tick();
        result.push(entries
            ? new ExpressionArray([key, collectionValue(target, key)])
            : collectionValue(target, key));
    }
    return new ExpressionArray(result);
}

function createObjectNamespace() {
    const members = new Map();
    members.set("keys", new CallableValue((args, state) => {
        return new ExpressionArray(collectionKeys(args[0], state));
    }));
    members.set("values", new CallableValue((args, state) => {
        const target = args[0];
        return collectionResult(target, collectionKeys(target, state), state,
            false);
    }));
    members.set("entries", new CallableValue((args, state) => {
        const target = args[0];
        return collectionResult(target, collectionKeys(target, state), state,
            true);
    }));
    members.set("hasOwn", new CallableValue((args, state) => {
        const target = args[0];
        if (!(target instanceof ExpressionObject) &&
            !(target instanceof ExpressionArray)) {
            throw new TypeError(
                "Object.hasOwn requires an object or array");
        }
        const key = assertSafeKey(propertyKey(args[1], state.limits));
        if (target instanceof ExpressionObject) {
            return target.properties.has(key);
        }
        if (key === "length") return true;
        return ARRAY_INDEX.test(key) && Number(key) < target.items.length;
    }));
    return new NamespaceValue(members);
}

function createArrayNamespace() {
    const members = new Map();
    members.set("isArray", new CallableValue((args) =>
        args[0] instanceof ExpressionArray));
    return new NamespaceValue(members);
}

function arrayAt(receiver, args) {
    const items = receiver.items;
    const integer = toIntegerOrInfinity(args[0], 0);
    if (!Number.isFinite(integer)) return undefined;
    const index = integer >= 0 ? integer : items.length + integer;
    return index >= 0 && index < items.length ? items[index] : undefined;
}

function arrayConcat(receiver, args, state) {
    const limits = state.limits;
    const result = [...receiver.items];
    for (const arg of args) {
        if (arg instanceof ExpressionArray) {
            for (const item of arg.items) {
                state.tick();
                if (result.length >= limits.maxArrayLength) {
                    throw limitError("maxArrayLength", limits.maxArrayLength);
                }
                result.push(item);
            }
        } else {
            state.tick();
            if (result.length >= limits.maxArrayLength) {
                throw limitError("maxArrayLength", limits.maxArrayLength);
            }
            result.push(arg);
        }
    }
    return new ExpressionArray(result);
}

function arrayFind(receiver, args, state, wantIndex) {
    const items = receiver.items;
    const fn = requireCallable(args[0], "find callback");
    for (let index = 0; index < items.length; ++index) {
        state.tick();
        const matched = callValue(fn, [items[index], index, receiver], state);
        if (matched) return wantIndex ? index : items[index];
    }
    return wantIndex ? -1 : undefined;
}

function arrayFilterOrMap(receiver, args, state, isMap) {
    const items = receiver.items;
    const fn = requireCallable(args[0], "array callback");
    const result = [];
    for (let index = 0; index < items.length; ++index) {
        state.tick();
        const mapped = callValue(fn, [items[index], index, receiver], state);
        if (isMap) {
            checkArrayLength(result.length + 1, state.limits);
            result.push(mapped);
        } else if (mapped) {
            checkArrayLength(result.length + 1, state.limits);
            result.push(items[index]);
        }
    }
    return new ExpressionArray(result);
}

function arrayReduce(receiver, args, state, fromRight) {
    const items = receiver.items;
    const fn = requireCallable(args[0], "reduce callback");
    const length = items.length;
    const hasInitial = args.length >= 2;
    let index;
    let accumulator;
    let step;
    if (hasInitial) {
        accumulator = args[1];
        index = fromRight ? length - 1 : 0;
        step = fromRight ? -1 : 1;
    } else {
        if (length === 0) {
            throw new TypeError("reduce of empty array with no initial value");
        }
        accumulator = fromRight ? items[length - 1] : items[0];
        index = fromRight ? length - 2 : 1;
        step = fromRight ? -1 : 1;
    }
    for (; index >= 0 && index < length; index += step) {
        state.tick();
        accumulator = callValue(fn,
            [accumulator, items[index], index, receiver], state);
    }
    return accumulator;
}

function flattenInto(items, depth, output, state, limits) {
    for (const item of items) {
        state.tick();
        if (item instanceof ExpressionArray && depth > 0) {
            const nextDepth = depth === Infinity ? Infinity : depth - 1;
            flattenInto(item.items, nextDepth, output, state, limits);
        } else {
            if (output.length >= limits.maxArrayLength) {
                throw limitError("maxArrayLength", limits.maxArrayLength);
            }
            output.push(item);
        }
    }
}

function arrayFlat(receiver, args, state) {
    let depth = 1;
    if (args.length > 0 && args[0] !== undefined) {
        const number = primitiveToNumber(args[0], "depth");
        if (Number.isNaN(number)) depth = 0;
        else if (!Number.isFinite(number)) depth = number > 0 ? Infinity : 0;
        else depth = Math.max(0, Math.trunc(number));
    }
    const output = [];
    flattenInto(receiver.items, depth, output, state, state.limits);
    return new ExpressionArray(output);
}

function arrayIncludes(receiver, args, state, strict) {
    const items = receiver.items;
    const fromIndex = args.length > 1 ?
        clampIndex(args[1], items.length, 0) : 0;
    for (let index = fromIndex; index < items.length; ++index) {
        state.tick();
        const item = items[index];
        const target = args[0];
        if (strict ? item === target :
            (item === target ||
             (Number.isNaN(item) && Number.isNaN(target)))) {
            return index;
        }
    }
    return -1;
}

function arrayLastIndexOf(receiver, args, state) {
    const items = receiver.items;
    let start = items.length - 1;
    if (args.length > 1) {
        start = toIntegerOrInfinity(args[1], 0);
        if (start === Infinity) start = items.length - 1;
        if (start === -Infinity) return -1;
        if (start < 0) start = items.length + start;
        start = Math.min(start, items.length - 1);
    }
    for (let index = start; index >= 0; --index) {
        state.tick();
        if (items[index] === args[0]) return index;
    }
    return -1;
}

function joinElement(value, state, depth) {
    if (value === null || value === undefined) return "";
    if (isPrimitive(value)) return String(value);
    if (value instanceof ExpressionArray) {
        if (depth > state.limits.maxDepth) {
            throw limitError("maxDepth", state.limits.maxDepth);
        }
        const pieces = [];
        let total = 0;
        for (let index = 0; index < value.items.length; ++index) {
            state.tick();
            if (index > 0) total += 1;
            const piece = joinElement(value.items[index], state, depth + 1);
            total += piece.length;
            if (total > state.limits.maxStringLength) {
                throw limitError("maxStringLength",
                    state.limits.maxStringLength);
            }
            pieces.push(piece);
        }
        return pieces.join(",");
    }
    if (value instanceof ExpressionObject) return "[object Object]";
    throw new TypeError("value cannot be joined");
}

function arrayJoin(receiver, args, state) {
    let separator = ",";
    if (args.length > 0 && args[0] !== undefined) {
        separator = primitiveToString(args[0], "separator");
        checkStringLength(separator, state.limits);
    }
    let result = "";
    for (let index = 0; index < receiver.items.length; ++index) {
        state.tick();
        if (index > 0) {
            if (result.length + separator.length >
                state.limits.maxStringLength) {
                throw limitError("maxStringLength",
                    state.limits.maxStringLength);
            }
            result += separator;
        }
        const piece = joinElement(receiver.items[index], state, 0);
        if (result.length + piece.length > state.limits.maxStringLength) {
            throw limitError("maxStringLength", state.limits.maxStringLength);
        }
        result += piece;
    }
    return result;
}

function arraySlice(receiver, args, state) {
    const length = receiver.items.length;
    const start = clampIndex(args[0], length, 0);
    const end = args.length > 1 ?
        clampIndex(args[1], length, length) : length;
    const stop = Math.max(start, end);
    checkArrayLength(stop - start, state.limits);
    const result = receiver.items.slice(start, stop);
    state.tick(result.length);
    return new ExpressionArray(result);
}

function arrayMethod(receiver, name) {
    if (!ARRAY_METHODS.has(name)) return undefined;
    return new CallableValue((args, state) => {
        state.tick();
        const items = receiver.items;
        switch (name) {
            case "at": return arrayAt(receiver, args);
            case "concat": return arrayConcat(receiver, args, state);
            case "every":
            case "some": {
                const wantEvery = name === "every";
                const fn = requireCallable(args[0], `${name} callback`);
                for (let index = 0; index < items.length; ++index) {
                    state.tick();
                    const matched = callValue(fn,
                        [items[index], index, receiver], state);
                    if (wantEvery ? !matched : matched) {
                        return !wantEvery;
                    }
                }
                return wantEvery;
            }
            case "filter": return arrayFilterOrMap(
                receiver, args, state, false);
            case "map": return arrayFilterOrMap(receiver, args, state, true);
            case "find": return arrayFind(receiver, args, state, false);
            case "findIndex": return arrayFind(receiver, args, state, true);
            case "flat": return arrayFlat(receiver, args, state);
            case "includes": return arrayIncludes(
                receiver, args, state, false) >= 0;
            case "indexOf": return arrayIncludes(receiver, args, state, true);
            case "join": return arrayJoin(receiver, args, state);
            case "lastIndexOf": return arrayLastIndexOf(
                receiver, args, state);
            case "reduce": return arrayReduce(receiver, args, state, false);
            case "reduceRight": return arrayReduce(
                receiver, args, state, true);
            case "slice": return arraySlice(receiver, args, state);
            default: return undefined;
        }
    });
}

function checkRepeatLength(receiver, args, limits) {
    if (args.length === 0 || args[0] === undefined) return;
    const count = primitiveToNumber(args[0], "count");
    if (Number.isNaN(count) || count <= 0) return;
    if (!Number.isFinite(count)) {
        throw limitError("maxStringLength", limits.maxStringLength);
    }
    if (receiver.length * Math.trunc(count) > limits.maxStringLength) {
        throw limitError("maxStringLength", limits.maxStringLength);
    }
}

function checkPadLength(receiver, args, limits) {
    if (args.length === 0 || args[0] === undefined) return;
    const target = primitiveToNumber(args[0], "target length");
    if (Number.isNaN(target) || target <= receiver.length) return;
    if (!Number.isFinite(target) || target > limits.maxStringLength) {
        throw limitError("maxStringLength", limits.maxStringLength);
    }
}

// Exact length of a string-pattern replacement after expanding `$` forms.
// A string pattern has no capture groups, so `$n`/`$<name>` stay literal.
function replacementLength(replacement, matchLength, prefixLength,
                           suffixLength) {
    let length = 0;
    for (let index = 0; index < replacement.length; ++index) {
        const char = replacement[index];
        if (char !== "$" || index + 1 >= replacement.length) {
            length += 1;
            continue;
        }
        const next = replacement[index + 1];
        if (next === "$") {
            length += 1;
        } else if (next === "&") {
            length += matchLength;
        } else if (next === "`") {
            length += prefixLength;
        } else if (next === "'") {
            length += suffixLength;
        } else {
            length += 2;
        }
        index += 1;
    }
    return length;
}

function checkReplaceLength(name, receiver, args, state) {
    const pattern = String(args[0]);
    const replacement = String(args[1]);
    const limits = state.limits;
    if (pattern === "") {
        if (name === "replace") {
            state.tick();
            const length = receiver.length +
                replacementLength(replacement, 0, 0, receiver.length);
            if (length > limits.maxStringLength) {
                throw limitError("maxStringLength",
                    limits.maxStringLength);
            }
            return;
        }
        let length = receiver.length;
        for (let position = 0; position <= receiver.length; ++position) {
            state.tick();
            length += replacementLength(replacement, 0, position,
                receiver.length - position);
            if (length > limits.maxStringLength) {
                throw limitError("maxStringLength",
                    limits.maxStringLength);
            }
        }
        return;
    }
    let length = receiver.length;
    let position = 0;
    for (;;) {
        const found = receiver.indexOf(pattern, position);
        if (found < 0) return;
        state.tick();
        length += replacementLength(replacement, pattern.length, found,
            receiver.length - found - pattern.length) - pattern.length;
        if (length > limits.maxStringLength) {
            throw limitError("maxStringLength", limits.maxStringLength);
        }
        if (name === "replace") return;
        position = found + pattern.length;
    }
}

function translateStringResult(result, state) {
    const limits = state.limits;
    if (typeof result === "string") return checkStringLength(result, limits);
    if (Array.isArray(result)) {
        checkArrayLength(result.length, limits);
        const items = [];
        for (const item of result) {
            state.tick();
            items.push(checkStringLength(item, limits));
        }
        return new ExpressionArray(items);
    }
    return result;
}

function stringMethod(receiver, name) {
    if (!STRING_METHODS.has(name)) return undefined;
    return new CallableValue((args, state) => {
        state.tick();
        rejectNonPrimitiveArgs(args, `String.prototype.${name}`);
        if (name === "repeat") {
            checkRepeatLength(receiver, args, state.limits);
            if (receiver.length === 0) {
                const count = args.length > 0 && args[0] !== undefined ?
                    primitiveToNumber(args[0], "count") : 0;
                if (Number.isNaN(count) || count >= 0) return "";
            }
        } else if (name === "padStart" || name === "padEnd") {
            checkPadLength(receiver, args, state.limits);
        } else if (name === "replace" || name === "replaceAll") {
            checkReplaceLength(name, receiver, args, state);
        }
        const result = String.prototype[name].apply(receiver, args);
        return translateStringResult(result, state);
    });
}

export function createGlobals() {
    const globals = new Map();
    globals.set("undefined", undefined);
    globals.set("NaN", NaN);
    globals.set("Infinity", Infinity);
    globals.set("Math", createMathNamespace());
    globals.set("Number", createNumberNamespace());
    globals.set("Object", createObjectNamespace());
    globals.set("Array", createArrayNamespace());
    globals.set("String", new CallableValue(stringCall));
    globals.set("Boolean", new CallableValue(booleanCall));
    return globals;
}

export function getArrayMethod(receiver, name) {
    return arrayMethod(receiver, name);
}

export function getStringMethod(receiver, name) {
    return stringMethod(receiver, name);
}
