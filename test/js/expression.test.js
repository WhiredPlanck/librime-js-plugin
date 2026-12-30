import test from "node:test";
import assert from "node:assert/strict";

import { expression, formatValue } from "../../sample/js/utils/expression.js";

const evaluator = expression();

function evaluate(source) {
    return evaluator.evaluate(source);
}

function assertSyntaxError(source, pattern) {
    assert.throws(() => evaluate(source), (error) => {
        assert.ok(error instanceof SyntaxError);
        assert.equal(typeof error.position, "number");
        if (pattern) assert.match(error.message, pattern);
        return true;
    });
}

function assertLimitError(options, source, limit) {
    const limited = expression({ limits: options });
    assert.throws(() => limited.evaluate(source), (error) => {
        assert.ok(error instanceof RangeError);
        assert.equal(error.limit, limit);
        return true;
    });
}

test("expression arithmetic follows JavaScript operators and precedence", () => {
    assert.equal(evaluate("1 + 2 * 3"), 7);
    assert.equal(evaluate("(1 + 2) * 3"), 9);
    assert.equal(evaluate("2 ** 3 ** 2"), 512);
    assert.equal(evaluate("(-2) ** 2"), 4);
    assert.equal(evaluate("2 ** -1"), 0.5);
    assert.equal(evaluate("5 % 2"), 1);
    assert.equal(evaluate("-5 % 2"), -1);
    assert.equal(evaluate("1 / 0"), Infinity);
    assert.equal(evaluate("-1 / 0"), -Infinity);
    assert.ok(Number.isNaN(evaluate("0 / 0")));
    assert.equal(evaluate("1 + '2'"), "12");
    assert.equal(evaluate("'1' + true"), "1true");
    assert.equal(evaluate("+'2'"), 2);
    assert.equal(evaluate("-true"), -1);
    assert.equal(evaluate("+null"), 0);
    assert.throws(() => evaluate("{a: 1} + 1"), /does not accept object/);
    assert.throws(() => evaluate("[1] * 2"), /does not accept array/);
    assertSyntaxError("-2 ** 2", /unary expression/);
});

test("expression equality, comparison and logical operators are strict", () => {
    assert.equal(evaluate("1 === 1"), true);
    assert.equal(evaluate("1 === '1'"), false);
    assert.equal(evaluate("1 !== '1'"), true);
    assert.equal(evaluate("1 < 2"), true);
    assert.equal(evaluate("'a' < 'b'"), true);
    assert.throws(() => evaluate("1 < '2'"), TypeError);
    assert.equal(evaluate("1 && 'x'"), "x");
    assert.equal(evaluate("0 && 'x'"), 0);
    assert.equal(evaluate("0 || 'x'"), "x");
    assert.equal(evaluate("'a' || 'b'"), "a");
    assert.equal(evaluate("null ?? 5"), 5);
    assert.equal(evaluate("0 ?? 5"), 0);
    assert.equal(evaluate("false ?? 5"), false);
    assert.equal(evaluate("true ? 1 : 2"), 1);
    assert.equal(evaluate("false ? 1 : false ? 2 : 3"), 3);
    assert.equal(evaluate("!0"), true);
    assert.equal(evaluate("typeof null"), "object");
    assert.equal(evaluate("typeof undefined"), "undefined");
    assert.equal(evaluate("typeof (x => x)"), "function");
    assert.equal(evaluate("typeof Math"), "object");
    assert.equal(evaluate("typeof Number"), "function");
    assert.equal(evaluate("typeof missing"), "undefined");
    assert.equal(evaluate("typeof (missing)"), "undefined");
    assert.equal(evaluate("true || missing"), true);
    assert.equal(evaluate("false && missing"), false);
    assert.equal(evaluate("true ? 1 : missing"), 1);
    assert.equal(evaluate("false ? missing : 2"), 2);
    assertSyntaxError("1 == '1'", /loose equality/);
    assertSyntaxError("1 != '1'", /loose equality/);
    assertSyntaxError("1 ?? 2 || 3", /cannot mix/);
    assertSyntaxError("1 || 2 ?? 3", /cannot mix/);
});

test("expression literals support JavaScript numeric, string and container forms", () => {
    assert.equal(evaluate("0x10"), 16);
    assert.equal(evaluate("1e3"), 1000);
    assert.equal(evaluate(".5"), 0.5);
    assert.equal(evaluate("1."), 1);
    assert.equal(evaluate("'a\\nb'"), "a\nb");
    assert.equal(evaluate("\"\\u{1F600}\""), "😀");
    assert.equal(evaluate("'\\x41'"), "A");
    assert.deepEqual(evaluate("[1, 2, 3,]"), [1, 2, 3]);
    assert.deepEqual(evaluate("({a: 1, b: 2,})"), { a: 1, b: 2 });
    assert.deepEqual(evaluate("({[1 + 1]: 'two'})"), { 2: "two" });
    assert.deepEqual(evaluate("({'a-b': 1})"), { "a-b": 1 });
    assert.equal(evaluate("({1: 'one'})[1]"), "one");
    assert.equal(evaluate("undefined"), undefined);
    assert.equal(evaluate("null"), null);
    assert.equal(evaluate("true"), true);
    assert.equal(evaluate("false"), false);
    assert.equal(evaluate("NaN"), NaN);
    assert.equal(evaluate("Infinity"), Infinity);
    assertSyntaxError("01", /invalid numeric literal/);
    assertSyntaxError("0x", /invalid numeric literal/);
    assertSyntaxError("1e", /invalid numeric literal/);
    assertSyntaxError("'unterminated", /unterminated string/);
    assertSyntaxError("'\\xZZ'", /hexadecimal escape/);
    assertSyntaxError("'\\01'", /legacy octal/);
    assertSyntaxError("'\\8'", /legacy octal/);
    assertSyntaxError("`template`", /template literals/);
    assertSyntaxError("1 // comment", /comments are not supported/);
});

test("expression access is limited to own data and safe built-ins", () => {
    assert.equal(evaluate("[10, 20][1]"), 20);
    assert.equal(evaluate("[10, 20].length"), 2);
    assert.equal(evaluate("[10, 20][5]"), undefined);
    assert.equal(evaluate("'abc'[1]"), "b");
    assert.equal(evaluate("'abc'.length"), 3);
    assert.equal(evaluate("({a: 1}).a"), 1);
    assert.equal(evaluate("({a: 1}).b"), undefined);
    assert.equal(evaluate("({}).toString"), undefined);
    assert.equal(evaluate("({}).missing"), undefined);
    assert.equal(evaluate("({f: x => x + 1}).f(2)"), 3);
    assert.throws(() => evaluate("({})['__proto__']"), /not accessible/);
    assert.throws(() => evaluate("({}).constructor"), /not accessible/);
    assert.throws(() => evaluate("({}).prototype"), /not accessible/);
    assert.throws(() => evaluate("[1].__proto__"), /not accessible/);
    assert.throws(() => evaluate("'abc'.constructor"), /not accessible/);
    assert.throws(() => evaluate("Math.constructor"), /not accessible/);
    assert.throws(() => evaluate("([1].map).constructor"), /not accessible/);
    assert.throws(() => evaluate("({['__proto__']: 1})"), /not accessible/);
    assertSyntaxError("({__proto__: 1})", /not allowed/);
    assert.equal(evaluate("({}.missing)"), undefined);
});

test("expression arrow functions and higher-order array methods work", () => {
    assert.deepEqual(evaluate("[1, 2, 3].map(x => x * 2)"), [2, 4, 6]);
    assert.deepEqual(evaluate("[1, 2, 3].map((x, i) => x + i)"), [1, 3, 5]);
    assert.deepEqual(evaluate("[1, 2, 3].filter(x => x > 1)"), [2, 3]);
    assert.equal(evaluate("[1, 2, 3].reduce((a, b) => a + b, 0)"), 6);
    assert.equal(evaluate("[1, 2, 3].reduce((a, b) => a + b)"), 6);
    assert.equal(evaluate("[1, 2].reduceRight((a, b) => a - b, 10)"), 7);
    assert.equal(evaluate("[1, 2, 3].every(x => x > 0)"), true);
    assert.equal(evaluate("[1, 2, 3].some(x => x > 2)"), true);
    assert.equal(evaluate("[1, 2, 3].find(x => x > 1)"), 2);
    assert.equal(evaluate("[1, 2, 3].findIndex(x => x > 1)"), 1);
    assert.equal(evaluate("((x => y => x + y)(2))(3)"), 5);
    assert.equal(evaluate("(() => 42)()"), 42);
    assert.deepEqual(evaluate("((a, b) => [a, b])(1)"), [1, undefined]);
    assert.equal(evaluate("(x => ({value: x}))(9).value"), 9);
    assert.equal(evaluate("((x, y) => x + y)(2, 3)"), 5);
    assert.equal(evaluate("(x => x)(1, 2)"), 1);
    assertSyntaxError("((a, a) => a)(1, 2)", /duplicate parameter/);
    assertSyntaxError("(arguments) => 1");
    assertSyntaxError("implements => 1");
    assertSyntaxError("x => { return x }", /arrow function body/);
    assertSyntaxError("x => {value: x}", /arrow function body/);
    assert.throws(() => evaluate("(x => x).constructor"), /not accessible/);
    assert.throws(() => evaluate("Object.keys(x => x)"), /require an object or array/);
    assert.throws(() => evaluate("[].reduce((a, b) => a + b)"), /empty array/);
});

test("expression numeric, conversion and namespace built-ins are whitelisted", () => {
    assert.equal(evaluate("Math.PI"), Math.PI);
    assert.equal(evaluate("Math.E"), Math.E);
    assert.equal(evaluate("Math.max(1, 5, 3)"), 5);
    assert.equal(evaluate("Math.sqrt(9)"), 3);
    assert.equal(evaluate("Math.abs(-4)"), 4);
    assert.equal(evaluate("Math.max()"), -Infinity);
    assert.equal(evaluate("Math.min()"), Infinity);
    assert.equal(evaluate("Math.min(1, 2)"), 1);
    assert.equal(evaluate("Number('42')"), 42);
    assert.equal(evaluate("Number()"), 0);
    assert.equal(evaluate("Number.isFinite('1')"), false);
    assert.equal(evaluate("Number.isFinite(1)"), true);
    assert.equal(evaluate("Number.isNaN(NaN)"), true);
    assert.equal(evaluate("Number.isInteger(2)"), true);
    assert.equal(evaluate("Number.isSafeInteger(2 ** 53)"), false);
    assert.equal(evaluate("Number.parseInt('10px', 10)"), 10);
    assert.equal(evaluate("Number.parseFloat('1.5px')"), 1.5);
    assert.equal(evaluate("Number.MAX_SAFE_INTEGER"), Number.MAX_SAFE_INTEGER);
    assert.equal(evaluate("String(123)"), "123");
    assert.equal(evaluate("String(null)"), "null");
    assert.equal(evaluate("Boolean(0)"), false);
    assert.equal(evaluate("Boolean([])"), true);
    assert.equal(evaluate("Array.isArray([])"), true);
    assert.equal(evaluate("Array.isArray({})"), false);
    assert.equal(evaluate("Object.hasOwn({a: 1}, 'a')"), true);
    assert.equal(evaluate("Object.hasOwn([1], 'length')"), true);
    assert.equal(evaluate("Object.hasOwn({a: 1}, 'b')"), false);
    assert.deepEqual(evaluate("Object.keys({b: 2, a: 1})"), ["b", "a"]);
    assert.deepEqual(evaluate("Object.values([4, 5])"), [4, 5]);
    assert.deepEqual(evaluate("Object.entries({a: 1})"), [["a", 1]]);
    assert.equal(typeof evaluate("Math.random()"), "number");
    const random = evaluate("Math.random()");
    assert.ok(random >= 0 && random < 1);
    assert.throws(() => evaluate("Math.constructor"), TypeError);
    assert.throws(() => evaluate("Number.constructor"), TypeError);
    assert.throws(() => evaluate("Object.constructor"), TypeError);
});

test("expression array methods are pure and do not expose mutators", () => {
    assert.deepEqual(evaluate("[1, 2, 3].at(-1)"), 3);
    assert.equal(evaluate("[1, 2, 3].at(5)"), undefined);
    assert.deepEqual(evaluate("[1, 2, 3].slice(1)"), [2, 3]);
    assert.deepEqual(evaluate("[1, 2, 3].slice(-2)"), [2, 3]);
    assert.deepEqual(evaluate("[1, 2].concat([3], 4)"), [1, 2, 3, 4]);
    assert.equal(evaluate("[1, 2, 3].includes(2)"), true);
    assert.equal(evaluate("[1, 2, 3].indexOf(2)"), 1);
    assert.equal(evaluate("[NaN].includes(NaN)"), true);
    assert.equal(evaluate("[NaN].indexOf(NaN)"), -1);
    assert.equal(evaluate("[1, 2, 3].lastIndexOf(2)"), 1);
    assert.equal(evaluate("[1, 2, 3].join('-')"), "1-2-3");
    assert.equal(evaluate("[1, null, 3].join('-')"), "1--3");
    assert.equal(evaluate("[[1, 2], [3]].join(';')"), "1,2;3");
    assert.deepEqual(evaluate("[[1, 2], [3]].flat()"), [1, 2, 3]);
    assert.deepEqual(evaluate("[[[1]], 2].flat(2)"), [1, 2]);
    assert.deepEqual(evaluate("[[[1]], 2].flat(Infinity)"), [1, 2]);
    assert.equal(evaluate("[1].push"), undefined);
    assert.equal(evaluate("[1].sort"), undefined);
    assert.throws(() => evaluate("[1].push(2)"), /not callable/);
    assert.throws(() => evaluate("[1].map(1)"), /must be a function/);
    assert.throws(() => evaluate("[1].filter(x => x.constructor)"), /not accessible/);
});

test("expression string methods are safe and length-checked", () => {
    assert.equal(evaluate("'abc'.at(-1)"), "c");
    assert.equal(evaluate("'abc'.charAt(1)"), "b");
    assert.equal(evaluate("'abc'.charCodeAt(0)"), 97);
    assert.equal(evaluate("'😀'.codePointAt(0)"), 128512);
    assert.equal(evaluate("'a'.concat('b', 'c')"), "abc");
    assert.equal(evaluate("'abc'.startsWith('ab')"), true);
    assert.equal(evaluate("'abc'.endsWith('bc')"), true);
    assert.equal(evaluate("'abc'.includes('b')"), true);
    assert.equal(evaluate("'abc'.indexOf('b')"), 1);
    assert.equal(evaluate("'abc'.lastIndexOf('c')"), 2);
    assert.equal(evaluate("'abc'.slice(-2)"), "bc");
    assert.equal(evaluate("'abc'.substring(1)"), "bc");
    assert.equal(evaluate("'abc'.toUpperCase()"), "ABC");
    assert.equal(evaluate("'ABC'.toLowerCase()"), "abc");
    assert.equal(evaluate("'  a  '.trim()"), "a");
    assert.equal(evaluate("'  a  '.trimStart()"), "a  ");
    assert.equal(evaluate("'  a  '.trimEnd()"), "  a");
    assert.equal(evaluate("'a'.padStart(4, '-')"), "---a");
    assert.equal(evaluate("'a'.padEnd(4, '-')"), "a---");
    assert.equal(evaluate("'a'.repeat(3)"), "aaa");
    assert.equal(evaluate("''.repeat(1000000)"), "");
    assert.equal(evaluate("'a-b-a'.replace('a', 'x')"), "x-b-a");
    assert.equal(evaluate("'a-b-a'.replaceAll('a', 'x')"), "x-b-x");
    assert.equal(evaluate("'a'.repeat(1000).replaceAll('a', '$&$&$&')")
        .length, 3000);
    assert.deepEqual(evaluate("'a-b'.split('-')"), ["a", "b"]);
    assert.throws(() => evaluate("'abc'.constructor"), /not accessible/);
    assert.throws(() => evaluate("'abc'.repeat(5000)"), /maxStringLength/);
    assert.throws(() => evaluate("'abc'.replace('a', x => x)"),
        /does not accept/);
    assert.throws(() =>
        evaluate("'a'.repeat(300).replaceAll('a', 'b'.repeat(300))"),
        /maxStringLength/);
    assert.equal(evaluate("'a'.map"), undefined);
});

test("expression syntax rejects unsupported JavaScript outside the subset", () => {
    for (const source of [
        "x = 1", "1; 2", "new Date()", "function () {}", "class A {}",
        "let x = 1", "var x = 1", "const x = 1", "return 1", "if (1) 2",
        "for (;;) {}", "while (true) {}", "this", "delete x", "void 0",
        "4 & 1", "1 | 2", "~1", "1 << 2", "1, 2", "[...x]", "x?.a",
        "({a})", "import x from 'y'", "1 +",
        "foo => ", "() =>", "a ? b", "({a: 1})[\"a\"", "1 ** ** 2",
    ]) {
        assertSyntaxError(source);
    }
    assert.throws(() => evaluate("eval('1')"), ReferenceError);
    assert.throws(() => evaluate("Function('return 1')"), ReferenceError);
    assert.throws(() => evaluate("globalThis"), ReferenceError);
});

test("expression limits stop oversized source, ASTs, results and recursion", () => {
    assertLimitError({ maxSourceLength: 5 }, "123456", "maxSourceLength");
    assertLimitError({
        maxSourceLength: 100,
        maxNodes: 3,
    }, "1 + 2 + 3 + 4", "maxNodes");
    assertLimitError({
        maxSourceLength: 100,
        maxDepth: 2,
    }, "((1))", "maxDepth");
    assertLimitError({ maxSteps: 2 }, "1 + 2 + 3", "maxSteps");
    assertLimitError({ maxSteps: 100 }, "'a'.repeat(100).split('')",
        "maxSteps");
    assertLimitError({ maxSteps: 100 },
        "Object.entries('a'.repeat(100).split(''))", "maxSteps");
    assertLimitError({ maxStringLength: 64 },
        "'ab'.repeat(32).replaceAll('ab', '$`')", "maxStringLength");
    assertLimitError({ maxStringLength: 64 },
        "'1'.repeat(64).replaceAll(1, '$`')", "maxStringLength");
    assertLimitError({ maxSourceLength: 100, maxStringLength: 4 },
        "({[1e100]: 1})", "maxStringLength");
    assertLimitError({
        maxCallDepth: 2,
    }, "[1].map(x => [2].map(y => y))", "maxCallDepth");
    assertLimitError({ maxStringLength: 5 }, "'abcdef'", "maxStringLength");
    assertLimitError({
        maxSourceLength: 100,
        maxStringLength: 5,
    }, "'abc' + 'def'", "maxStringLength");
    assertLimitError({
        maxSourceLength: 100,
        maxStringLength: 100,
    }, "'a'.repeat(50).replaceAll('a', 'b'.repeat(50))", "maxStringLength");
    assertLimitError({
        maxSourceLength: 100,
        maxArrayLength: 2,
    }, "[1, 2, 3]", "maxArrayLength");
    assertLimitError({
        maxSourceLength: 100,
        maxArrayLength: 2,
    }, "[1, 2].concat([3])", "maxArrayLength");
    assertLimitError({
        maxSourceLength: 100,
        maxSteps: 10,
    }, "[1, 2, 3, 4, 5, 6].map(x => x)", "maxSteps");
});

test("expression options validate extensions and copy host values", () => {
    const custom = expression({
        constants: { tax: 0.13, label: { value: "ok" } },
        functions: {
            double: (value) => value * 2,
            apply: (fn, value) => fn(value),
            each: (count, fn) => Array.from({ length: count }, (_, i) => fn(i)),
            make: () => ({ answer: 42 }),
            fail: () => {
                throw new Error("host failure");
            },
        },
    });
    assert.equal(custom.evaluate("double(21) + tax"), 42.13);
    assert.equal(custom.evaluate("apply(x => x * 3, 4)"), 12);
    const limited = expression({
        functions: { each: (count, fn) =>
            Array.from({ length: count }, (_, i) => fn(i)) },
        limits: { maxSteps: 100, maxCallDepth: 2 },
    });
    assert.throws(() => limited.evaluate("each(1000, i => i + 1)"),
        /maxSteps/);
    assert.throws(() =>
        limited.evaluate("each(1, () => each(1, () => each(1, () => 7)))"),
        /maxCallDepth/);
    assert.deepEqual(custom.evaluate("make()"), { answer: 42 });
    assert.equal(custom.evaluate("label.value"), "ok");
    assert.throws(() => custom.evaluate("fail()"), /host failure/);

    const first = custom.evaluate("label");
    first.value = "changed";
    assert.equal(custom.evaluate("label.value"), "ok");

    assert.throws(() => expression({ constants: { obj: new Date() } }),
        /plain objects and arrays/);
    const cyclic = {};
    cyclic.self = cyclic;
    assert.throws(() => expression({ constants: { cyclic } }),
        /cyclic host/);
    assert.throws(() => expression({ constants: { Math: 1 } }),
        /conflicts with a built-in/);
    assert.throws(() => expression({ constants: { "bad name": 1 } }),
        /invalid constant name/);
    assert.throws(() => expression({ functions: { Math: () => 1 } }),
        /conflicts with a built-in/);
    assert.throws(() => expression({ functions: { f: 1 } }),
        /must be a function/);
    assert.throws(() => expression({ unknown: true }), /unknown expression option/);
    assert.throws(() => expression({ limits: { unknown: 1 } }), /unknown limit/);
    assert.throws(() => expression({ limits: { maxSteps: 0 } }),
        /positive integer/);
    assert.throws(() => expression({ limits: { maxSteps: 1.5 } }),
        /positive integer/);
    assert.throws(() => expression({ limits: null }), /plain object/);
    assert.throws(() => expression({ functions: { bad: () => new Date() } })
        .evaluate("bad()"), /plain objects and arrays/);
    assert.throws(() => expression({ functions: { bad: () => () => 1 } })
        .evaluate("bad()"), /unsupported host value/);
});

test("expression parse results are reusable and independent", () => {
    const parsed = evaluator.parse("1 + 2");
    assert.equal(parsed.evaluate(), 3);
    assert.equal(parsed.evaluate(), 3);

    const arrayExpression = evaluator.parse("[1, 2]");
    const first = arrayExpression.evaluate();
    first[0] = 99;
    assert.deepEqual(arrayExpression.evaluate(), [1, 2]);

    assert.throws(() => evaluator.parse(123), TypeError);
});

test("formatValue displays JavaScript-like results with bounded output", () => {
    assert.equal(formatValue(3.5), "3.5");
    assert.equal(formatValue(NaN), "NaN");
    assert.equal(formatValue(Infinity), "Infinity");
    assert.equal(formatValue(-0), "0");
    assert.equal(formatValue("hello"), "hello");
    assert.equal(formatValue(null), "null");
    assert.equal(formatValue(undefined), "undefined");
    assert.equal(formatValue([1, "x"]), '[1, "x"]');
    assert.equal(formatValue({ a: 1, b: "x" }), '{ a: 1, b: "x" }');
    assert.equal(formatValue({ "a-b": 1 }), '{ "a-b": 1 }');
    assert.equal(formatValue({ nested: { "a-b": "x" } }),
        '{ nested: { "a-b": "x" } }');
    assert.equal(formatValue(evaluate("x => x")), "[Function]");

    const long = formatValue("x".repeat(5000));
    assert.equal(long.length, 4096);
    assert.ok(long.endsWith("…"));

    let nested = 1;
    for (let depth = 0; depth < 40; ++depth) nested = [nested];
    const formatted = formatValue(nested);
    assert.ok(formatted.length <= 4096);
    assert.match(formatted, /\[Array\]/);
});
