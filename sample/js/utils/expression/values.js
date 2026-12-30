// Value model for the expression evaluator. Expression data never exposes
// host objects, prototypes or functions directly.

import { limitError } from "./errors.js";

export const MISSING = Symbol("missing");

export const FORBIDDEN_KEYS = new Set([
    "__proto__",
    "constructor",
    "prototype",
]);

export class ExpressionArray {
    constructor(items) {
        this.items = items;
    }
}

export class ExpressionObject {
    constructor(properties = new Map()) {
        this.properties = properties;
    }
}

export class NamespaceValue {
    constructor(members, call = null) {
        this.members = members;
        this.call = call;
    }
}

export class CallableValue {
    constructor(invoke) {
        this.invoke = invoke;
    }
}

export class Scope {
    constructor(parent = null, bindings = new Map()) {
        this.parent = parent;
        this.bindings = bindings;
    }

    define(name, value) {
        this.bindings.set(name, value);
    }

    lookup(name) {
        for (let scope = this; scope; scope = scope.parent) {
            if (scope.bindings.has(name)) return scope.bindings.get(name);
        }
        return MISSING;
    }
}

export class EvaluationState {
    constructor(limits) {
        this.limits = limits;
        this.steps = 0;
        this.callDepth = 0;
    }

    tick(count = 1) {
        this.steps += count;
        if (this.steps > this.limits.maxSteps) {
            throw limitError("maxSteps", this.limits.maxSteps);
        }
    }

    enterCall() {
        this.callDepth += 1;
        if (this.callDepth > this.limits.maxCallDepth) {
            throw limitError("maxCallDepth", this.limits.maxCallDepth);
        }
    }

    leaveCall() {
        this.callDepth -= 1;
    }
}

export function isPrimitive(value) {
    return value === null ||
        (typeof value !== "object" && typeof value !== "function");
}

export function isCallable(value) {
    return value instanceof CallableValue ||
        (value instanceof NamespaceValue &&
            typeof value.call === "function");
}

export function callValue(value, args, state) {
    if (!isCallable(value)) {
        throw new TypeError("value is not callable");
    }
    state.enterCall();
    try {
        state.tick();
        if (value instanceof CallableValue) return value.invoke(args, state);
        return value.call(args, state);
    } finally {
        state.leaveCall();
    }
}

export function checkStringLength(value, limits) {
    if (typeof value === "string" && value.length > limits.maxStringLength) {
        throw limitError("maxStringLength", limits.maxStringLength);
    }
    return value;
}

export function checkArrayLength(length, limits) {
    if (length > limits.maxArrayLength) {
        throw limitError("maxArrayLength", limits.maxArrayLength);
    }
    return length;
}

export function propertyKey(value) {
    if (!isPrimitive(value)) {
        throw new TypeError("property keys must be primitive values");
    }
    return String(value);
}

export function assertSafeKey(key) {
    if (FORBIDDEN_KEYS.has(key)) {
        throw new TypeError(`property '${key}' is not accessible`);
    }
    return key;
}

export function runtimeTypeof(value) {
    if (isCallable(value)) return "function";
    if (value === null) return "object";
    if (value instanceof ExpressionArray ||
        value instanceof ExpressionObject ||
        value instanceof NamespaceValue) {
        return "object";
    }
    return typeof value;
}

export function isTruthy(value) {
    return Boolean(value);
}

export function typeName(value) {
    if (value === null) return "null";
    if (value instanceof ExpressionArray) return "array";
    if (value instanceof ExpressionObject) return "object";
    if (value instanceof NamespaceValue) return "namespace";
    if (value instanceof CallableValue) return "function";
    return typeof value;
}

function publicCallable(callable, limits) {
    return (...args) => {
        const state = new EvaluationState(limits);
        const converted = args.map((arg) => fromHostValue(arg, limits));
        const result = callValue(callable, converted, state);
        return toPublicValue(result, limits);
    };
}

function defineDataProperty(target, key, value) {
    Object.defineProperty(target, key, {
        value,
        enumerable: true,
        writable: true,
        configurable: true,
    });
}

export function toPublicValue(value, limits, seen = new Set()) {
    if (isPrimitive(value)) return value;
    if (value instanceof ExpressionArray) {
        if (seen.has(value)) throw new TypeError("cyclic value");
        seen.add(value);
        try {
            return value.items.map((item) =>
                toPublicValue(item, limits, seen));
        } finally {
            seen.delete(value);
        }
    }
    if (value instanceof ExpressionObject) {
        if (seen.has(value)) throw new TypeError("cyclic value");
        seen.add(value);
        try {
            const result = {};
            for (const [key, item] of value.properties) {
                defineDataProperty(result, key,
                    toPublicValue(item, limits, seen));
            }
            return result;
        } finally {
            seen.delete(value);
        }
    }
    if (value instanceof CallableValue) {
        return publicCallable(value, limits);
    }
    if (value instanceof NamespaceValue) {
        if (typeof value.call === "function") {
            const result = publicCallable(value, limits);
            for (const [key, item] of value.members) {
                defineDataProperty(result, key,
                    toPublicValue(item, limits, seen));
            }
            return Object.freeze(result);
        }
        const result = {};
        for (const [key, item] of value.members) {
            defineDataProperty(result, key,
                toPublicValue(item, limits, seen));
        }
        return Object.freeze(result);
    }
    throw new TypeError(`unsupported value type: ${typeName(value)}`);
}

export function fromHostValue(value, limits, seen = new Set(), depth = 0) {
    if (value === null) return null;
    const type = typeof value;
    if (type === "undefined" || type === "boolean" ||
        type === "number" || type === "string") {
        if (type === "string") checkStringLength(value, limits);
        return value;
    }
    if (type === "bigint" || type === "symbol" || type === "function") {
        throw new TypeError(`unsupported host value type: ${type}`);
    }
    if (depth > limits.maxDepth) {
        throw limitError("maxDepth", limits.maxDepth);
    }
    if (seen.has(value)) {
        throw new TypeError("cyclic host values are not supported");
    }
    if (Array.isArray(value)) {
        checkArrayLength(value.length, limits);
        seen.add(value);
        try {
            const items = [];
            for (const item of value) {
                items.push(fromHostValue(item, limits, seen, depth + 1));
            }
            return new ExpressionArray(items);
        } finally {
            seen.delete(value);
        }
    }
    const prototype = Object.getPrototypeOf(value);
    if (prototype !== Object.prototype && prototype !== null) {
        throw new TypeError("only plain objects and arrays are supported");
    }
    const keys = Object.keys(value);
    checkArrayLength(keys.length, limits);
    seen.add(value);
    try {
        const properties = new Map();
        for (const key of keys) {
            assertSafeKey(key);
            checkStringLength(key, limits);
            properties.set(key,
                fromHostValue(value[key], limits, seen, depth + 1));
        }
        return new ExpressionObject(properties);
    } finally {
        seen.delete(value);
    }
}
