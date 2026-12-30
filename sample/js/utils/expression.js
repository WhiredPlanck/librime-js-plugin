// Public entry point for the safe JavaScript expression evaluator.
//
// Expressions are parsed into an AST and interpreted with a whitelist only;
// no eval(), Function constructor or QuickJS string compilation is involved.

import { parse as parseSource } from "./expression/parser.js";
import { evaluateAst } from "./expression/evaluator.js";
import { createGlobals } from "./expression/methods.js";
import { formatValue } from "./expression/format.js";
import { isIdentifierName, RESERVED_WORDS } from "./expression/lexer.js";
import {
    CallableValue,
    EvaluationState,
    Scope,
    fromHostValue,
    toPublicValue,
} from "./expression/values.js";

const DEFAULT_LIMITS = Object.freeze({
    maxSourceLength: 512,
    maxNodes: 4096,
    maxDepth: 64,
    maxSteps: 100000,
    maxCallDepth: 64,
    maxStringLength: 4096,
    maxArrayLength: 4096,
});
const OPTION_NAMES = new Set(["constants", "functions", "limits"]);

function isPlainObject(value) {
    if (!value || typeof value !== "object" || Array.isArray(value)) {
        return false;
    }
    const prototype = Object.getPrototypeOf(value);
    return prototype === Object.prototype || prototype === null;
}

function normalizeLimits(input) {
    if (input === undefined) return { ...DEFAULT_LIMITS };
    if (!isPlainObject(input)) {
        throw new TypeError("limits must be a plain object");
    }
    const limits = { ...DEFAULT_LIMITS };
    for (const key of Object.keys(input)) {
        if (!Object.prototype.hasOwnProperty.call(DEFAULT_LIMITS, key)) {
            throw new TypeError(`unknown limit '${key}'`);
        }
        const value = input[key];
        if (!Number.isSafeInteger(value) || value <= 0) {
            throw new TypeError(`limit '${key}' must be a positive integer`);
        }
        limits[key] = value;
    }
    return limits;
}

function normalizeOptions(options) {
    if (options === undefined) return {};
    if (!isPlainObject(options)) {
        throw new TypeError("expression options must be a plain object");
    }
    for (const key of Object.keys(options)) {
        if (!OPTION_NAMES.has(key)) {
            throw new TypeError(`unknown expression option '${key}'`);
        }
    }
    return options;
}

function validateGlobalName(name, globals, kind) {
    if (!isIdentifierName(name) || RESERVED_WORDS.has(name) ||
        name === "undefined" || name === "eval" || name === "arguments") {
        throw new TypeError(`invalid ${kind} name '${name}'`);
    }
    if (globals.has(name)) {
        throw new TypeError(
            `${kind} '${name}' conflicts with a built-in name`);
    }
}

function addConstants(globals, constants, limits) {
    if (constants === undefined) return;
    if (!isPlainObject(constants)) {
        throw new TypeError("constants must be a plain object");
    }
    for (const name of Object.keys(constants)) {
        validateGlobalName(name, globals, "constant");
        globals.set(name, fromHostValue(constants[name], limits));
    }
}

function addFunctions(globals, functions, limits) {
    if (functions === undefined) return;
    if (!isPlainObject(functions)) {
        throw new TypeError("functions must be a plain object");
    }
    for (const name of Object.keys(functions)) {
        validateGlobalName(name, globals, "function");
        const hostFunction = functions[name];
        if (typeof hostFunction !== "function") {
            throw new TypeError(`function '${name}' must be a function`);
        }
        globals.set(name, new CallableValue((args, state) => {
            const hostArgs = args.map((arg) =>
                toPublicValue(arg, limits, state));
            const result = hostFunction(...hostArgs);
            return fromHostValue(result, limits);
        }));
    }
}

export function expression(options) {
    const normalized = normalizeOptions(options);
    const limits = normalizeLimits(normalized.limits);
    const globals = createGlobals();
    addConstants(globals, normalized.constants, limits);
    addFunctions(globals, normalized.functions, limits);
    const globalScope = new Scope(null, new Map(globals));

    function execute(ast) {
        const state = new EvaluationState(limits);
        const scope = new Scope(globalScope);
        state.enterActive();
        try {
            const result = evaluateAst(ast, scope, state);
            return toPublicValue(result, limits, state);
        } finally {
            state.leaveActive();
        }
    }

    return Object.freeze({
        parse(source) {
            const ast = parseSource(source, limits);
            return Object.freeze({
                evaluate() {
                    return execute(ast);
                },
            });
        },
        evaluate(source) {
            const ast = parseSource(source, limits);
            return execute(ast);
        },
    });
}

export { formatValue };
