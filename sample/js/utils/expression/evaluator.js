// AST evaluator and property dispatch for the expression language.

import { limitError } from "./errors.js";
import {
    CallableValue,
    ExpressionArray,
    ExpressionObject,
    NamespaceValue,
    MISSING,
    Scope,
    assertSafeKey,
    callValue,
    checkArrayLength,
    checkStringLength,
    isPrimitive,
    isTruthy,
    propertyKey,
    runtimeTypeof,
    typeName,
} from "./values.js";
import { getArrayMethod, getStringMethod } from "./methods.js";

const ARRAY_INDEX = /^(?:0|[1-9][0-9]*)$/;

function requirePrimitive(value, operation) {
    if (!isPrimitive(value)) {
        throw new TypeError(
            `${operation} does not accept ${typeName(value)} values`);
    }
    return value;
}

function applyUnary(operator, value) {
    if (operator === "typeof") return runtimeTypeof(value);
    if (operator === "!") return !isTruthy(value);
    requirePrimitive(value, `unary '${operator}'`);
    if (operator === "+") return +value;
    return -value;
}

function applyBinary(operator, left, right, state) {
    if (operator === "===") return left === right;
    if (operator === "!==") return left !== right;
    if (operator === "<" || operator === "<=" ||
        operator === ">" || operator === ">=") {
        const bothNumbers = typeof left === "number" &&
            typeof right === "number";
        const bothStrings = typeof left === "string" &&
            typeof right === "string";
        if (!bothNumbers && !bothStrings) {
            throw new TypeError(
                "relational comparison requires two numbers or two strings");
        }
        switch (operator) {
            case "<": return left < right;
            case "<=": return left <= right;
            case ">": return left > right;
            default: return left >= right;
        }
    }
    requirePrimitive(left, `operator '${operator}'`);
    requirePrimitive(right, `operator '${operator}'`);
    switch (operator) {
        case "+": {
            const result = left + right;
            if (typeof result === "string") {
                checkStringLength(result, state.limits);
            }
            return result;
        }
        case "-": return left - right;
        case "*": return left * right;
        case "/": return left / right;
        case "%": return left % right;
        case "**": return left ** right;
        default: throw new TypeError(`unsupported operator '${operator}'`);
    }
}

function evaluateObject(node, scope, state) {
    const properties = new Map();
    for (const property of node.properties) {
        let key;
        if (property.computed) {
            key = assertSafeKey(propertyKey(
                evaluateAst(property.key, scope, state), state.limits));
        } else {
            key = property.key;
        }
        if (!properties.has(key) &&
            properties.size >= state.limits.maxArrayLength) {
            throw limitError("maxArrayLength", state.limits.maxArrayLength);
        }
        properties.set(key, evaluateAst(property.value, scope, state));
    }
    return new ExpressionObject(properties);
}

function evaluateArray(node, scope, state) {
    const items = node.elements.map((element) =>
        evaluateAst(element, scope, state));
    checkArrayLength(items.length, state.limits);
    return new ExpressionArray(items);
}

function isUnresolvableIdentifier(node, scope) {
    while (node.type === "ParenthesizedExpression") {
        node = node.expression;
    }
    return node.type === "Identifier" &&
        scope.lookup(node.name) === MISSING;
}

function evaluateArrow(node, scope) {
    return new CallableValue((args, state) => {
        const callScope = new Scope(scope);
        for (let index = 0; index < node.params.length; ++index) {
            callScope.define(node.params[index], args[index]);
        }
        return evaluateAst(node.body, callScope, state);
    });
}

function evaluateMember(node, scope, state) {
    const object = evaluateAst(node.object, scope, state);
    const key = node.computed ?
        propertyKey(evaluateAst(node.property, scope, state), state.limits) :
        node.property;
    return getProperty(object, key);
}

function evaluateCall(node, scope, state) {
    const callee = evaluateAst(node.callee, scope, state);
    const args = node.args.map((arg) => evaluateAst(arg, scope, state));
    return callValue(callee, args, state);
}

function getProperty(value, key) {
    assertSafeKey(key);
    if (value instanceof ExpressionObject) {
        return value.properties.get(key);
    }
    if (value instanceof ExpressionArray) {
        if (key === "length") return value.items.length;
        if (ARRAY_INDEX.test(key)) {
            return value.items[Number(key)];
        }
        return getArrayMethod(value, key);
    }
    if (typeof value === "string") {
        if (key === "length") return value.length;
        if (ARRAY_INDEX.test(key)) {
            const index = Number(key);
            return index < value.length ? value[index] : undefined;
        }
        return getStringMethod(value, key);
    }
    if (value instanceof NamespaceValue) {
        return value.members.get(key);
    }
    if (value instanceof CallableValue) {
        throw new TypeError("property access is not supported on functions");
    }
    if (value === null || value === undefined) {
        throw new TypeError(`cannot read property '${key}' of ${String(value)}`);
    }
    throw new TypeError(
        `property access is not supported on ${typeName(value)}`);
}

export function evaluateAst(node, scope, state) {
    state.tick();
    switch (node.type) {
        case "Literal":
            return node.value;
        case "Identifier": {
            const value = scope.lookup(node.name);
            if (value === MISSING) {
                throw new ReferenceError(`'${node.name}' is not defined`);
            }
            return value;
        }
        case "ParenthesizedExpression":
            return evaluateAst(node.expression, scope, state);
        case "ArrayExpression":
            return evaluateArray(node, scope, state);
        case "ObjectExpression":
            return evaluateObject(node, scope, state);
        case "UnaryExpression": {
            if (node.operator === "typeof" &&
                isUnresolvableIdentifier(node.argument, scope)) {
                return "undefined";
            }
            const value = evaluateAst(node.argument, scope, state);
            return applyUnary(node.operator, value);
        }
        case "BinaryExpression": {
            const left = evaluateAst(node.left, scope, state);
            const right = evaluateAst(node.right, scope, state);
            return applyBinary(node.operator, left, right, state);
        }
        case "LogicalExpression": {
            const left = evaluateAst(node.left, scope, state);
            if (node.operator === "&&") {
                if (!isTruthy(left)) return left;
            } else if (node.operator === "||") {
                if (isTruthy(left)) return left;
            } else if (left !== null && left !== undefined) {
                return left;
            }
            return evaluateAst(node.right, scope, state);
        }
        case "ConditionalExpression":
            return isTruthy(evaluateAst(node.test, scope, state)) ?
                evaluateAst(node.consequent, scope, state) :
                evaluateAst(node.alternate, scope, state);
        case "MemberExpression":
            return evaluateMember(node, scope, state);
        case "CallExpression":
            return evaluateCall(node, scope, state);
        case "ArrowFunctionExpression":
            return evaluateArrow(node, scope);
        default:
            throw new TypeError(`unsupported expression node '${node.type}'`);
    }
}
