# Safe JavaScript expressions

English | [简体中文](expression.zh-CN.md)

`sample/js/utils/expression.js` evaluates a restricted subset of JavaScript
expressions. It is a reference for calculator-like translators that need to parse
user input, without `eval`, `Function` or the engine's string compiler. The plugin
itself does not provide those interfaces; this module runs as a normal component
script with the same permissions as any other script.

```js
import { expression, formatValue } from "./utils/expression.js";

const evaluator = expression();
const value = evaluator.evaluate("2 * Math.sin(Math.PI / 2)");
formatValue(value); // "2"
```

The parser produces an immutable AST and an interpreter walks it using only a
fixed whitelist. No host JavaScript value, prototype or function is reachable
from an expression.

## API

### `expression(options?)`

Creates an evaluator. The returned object is frozen and has two methods:

- `evaluate(source)`: parses and evaluates `source`, returning a plain value.
- `parse(source)`: parses once and returns a frozen expression handle with
  `evaluate()`. Calling it again starts a fresh evaluation with the same
  limits; parsed expressions can be cached safely.

Every evaluation starts with a fresh scope. The global scope contains only the
built-ins below plus the optional extensions. Expression values use private
internal wrappers; returned arrays, objects and functions are fresh plain
copies, and mutating them does not change later evaluations.

### `formatValue(value)`

Formats a public value for display in a candidate comment:

- Strings are unquoted at the top level and JSON-quoted inside arrays/objects.
- Numbers use JavaScript `String(value)` (`NaN`, `Infinity`, `-Infinity`).
  `-0` formats as `"0"`.
- `null`, `undefined`, booleans, arrays and objects use a JavaScript-like
  shape: `[1, "x"]`, `{ a: 1, "a-b": "x" }`. Functions print `[Function]`.
- Output is capped at 4096 characters and ends with `…` when truncated.
  Nesting at depth 32 or deeper prints `[Array]` or `[Object]`.

This is a display formatter, not a JSON serializer.

### `options`

`expression` accepts only `{ constants, functions, limits }`:

- `constants`: a plain object copied into the global scope at creation time.
  Supported values are primitives, arrays and plain objects. Functions,
  symbols, BigInts, non-plain objects and cycles throw `TypeError`.
- `functions`: a plain object of trusted host callbacks. Each call receives
  plain copies of the expression arguments and must return a supported plain
  value (primitives, arrays, plain objects or `undefined`). Returning a
  function, non-plain object, cycle or unsupported value throws `TypeError`;
  exceptions from the callback propagate unchanged. Calls back into an
  expression function (for example, a host `apply(fn, value)`) are supported.
- `limits`: positive integers overriding the defaults below. Unknown option or
  limit names and invalid values throw `TypeError`.

Extension names must be valid JavaScript identifier names, must not be reserved
words, `undefined`, `eval` or `arguments`, and must not collide with built-in
names.

### Errors

- `SyntaxError`: invalid syntax or unsupported syntax; `.position` is the
  0-based UTF-16 source index when available.
- `ReferenceError`: an unknown identifier. There is no implicit global lookup.
  As in JavaScript, `typeof missingName` returns `"undefined"` instead of
  throwing.
- `TypeError`: invalid operand/property types, forbidden properties, or bad
  extension values.
- `RangeError`: a limit was exceeded; `.limit` names the limit.

## Limits

| Limit | Default | What it bounds |
| --- | ---: | --- |
| `maxSourceLength` | 512 | Source characters before tokenizing |
| `maxNodes` | 4096 | AST nodes produced by parsing |
| `maxDepth` | 64 | Nested expression/AST parsing depth, including parentheses |
| `maxSteps` | 100000 | Evaluated nodes, callback iterations and array/string steps |
| `maxCallDepth` | 64 | Nested expression and host function calls |
| `maxStringLength` | 4096 | Any produced string value or object key |
| `maxArrayLength` | 4096 | Array elements, array results and object property counts |

Limits are enforced while parsing and evaluating, but they do not replace
process-level limits for untrusted workloads. Keep extensions trusted: a
host callback's own work is not bounded by `maxSteps`, but expression functions
it calls synchronously share the active evaluation state and limits.

## Supported JavaScript subset

The syntax and semantics follow JavaScript for the supported subset:

- **Literals:** decimal numbers (including `1.5`, `.5`, `1.`, exponents),
  hexadecimal (`0x10`), single/double-quoted strings with JavaScript escapes
  (`\n`, `\t`, `\xHH`, `\uHHHH`, `\u{...}`), booleans, `null`, `undefined`,
  `NaN`, `Infinity`, array literals, object literals and arrow functions.
- **Operators:** member access `.` / `[]`, calls `()`, unary `! + - typeof`,
  exponent `**`, multiplicative `* / %`, additive `+ -`, relational
  `< <= > >=`, strict equality `=== !==`, logical `&& || ??` and conditional
  `? :`.
- **Precedence:** JavaScript precedence and associativity. `**` is
  right-associative and, as in JavaScript, `-2 ** 2` is a syntax error; write
  `(-2) ** 2` or `-(2 ** 2)`. `??` cannot be mixed with `&&`/`||` without
  parentheses.
- **Arithmetic:** primitive operands use JavaScript `ToNumber`/string
  concatenation rules, including division by zero producing `Infinity` and
  `%` being the JavaScript remainder. Arrays, objects and functions never get
  implicit `valueOf`/`toString` calls; using them in arithmetic, `Math`
  functions or `Number.parse*` throws `TypeError`.
- **Equality and order:** only strict `===` / `!==` exist; loose `==` / `!=`
  are syntax errors. Relational operators accept two numbers or two strings;
  mixed types throw `TypeError` rather than coercing.
- **Logic:** `&&`, `||` and `??` short-circuit and return operand values.
  All values use JavaScript truthiness.
- **Arrays and objects:** array/object literals support trailing commas.
  Object keys may be identifiers, strings, numbers or computed `[expr]` keys;
  computed keys must be primitive values. There are no holes, spread, shorthand
  properties, getters/setters, template literals or regular expressions.
- **Functions:** arrow functions with simple identifier parameters and an
  expression body: `x => x * 2`, `(x, y) => x + y`. Object literal bodies need
  parentheses: `x => ({ value: x })`. Block bodies and statements are not
  supported. A function is opaque: its properties cannot be accessed.
- **Property access:** own object properties, array length/indexes, string
  length/indexes and the whitelisted methods below. Missing properties are
  `undefined`. `__proto__`, `constructor` and `prototype` are rejected wherever
  a property is read or written; only explicit built-in namespaces and methods
  are exposed. Primitive numeric/boolean methods (such as `toFixed`) are not
  provided; convert with `String(...)` or `Number(...)` when needed.
- **Identifiers:** JavaScript identifier names, including Unicode identifiers.
  Reserved words, `undefined`, `eval` and `arguments` cannot be used as
  extension or parameter names. Duplicate arrow parameters and legacy octal
  string escapes are syntax errors, as in strict-mode modules.

### Intentionally unsupported

Statements, declarations, assignment, `var`/`let`/`const`, loops, `if`, blocks,
`new`, `class`, `this`, `delete`, `void`, `in`, `instanceof`, `typeof` on
unsupported host values, `function` declarations/expressions, optional
chaining, spread/rest, comma expressions, bitwise operators, `BigInt`, numeric
separators, loose equality, getters/setters, `import`/`export`, comments,
template literals, regular expressions, `eval`, `Function`, `Date`, `JSON`,
timers and host objects. Unsupported syntax is a `SyntaxError`; an unknown
global is a `ReferenceError`.

## Built-ins

Only these names are in the global scope initially:

| Name | Behavior |
| --- | --- |
| `undefined`, `NaN`, `Infinity` | JavaScript values |
| `Math` | Constants `E`, `LN2`, `LN10`, `LOG2E`, `LOG10E`, `PI`, `SQRT1_2`, `SQRT2`; functions `abs`, `acos`, `acosh`, `asin`, `asinh`, `atan`, `atan2`, `atanh`, `cbrt`, `ceil`, `clz32`, `cos`, `cosh`, `exp`, `expm1`, `floor`, `fround`, `hypot`, `imul`, `log`, `log10`, `log1p`, `log2`, `max`, `min`, `pow`, `random`, `round`, `sign`, `sin`, `sinh`, `sqrt`, `tan`, `tanh`, `trunc` |
| `Number` | Callable `Number(value)`; constants `EPSILON`, `MAX_SAFE_INTEGER`, `MAX_VALUE`, `MIN_SAFE_INTEGER`, `MIN_VALUE`, `NaN`, `NEGATIVE_INFINITY`, `POSITIVE_INFINITY`; `isFinite`, `isInteger`, `isNaN`, `isSafeInteger`, `parseFloat`, `parseInt` |
| `String(value)`, `Boolean(value)` | Primitive conversion functions; `String` and callable `Number` reject non-primitives |
| `Object` | `keys`, `values`, `entries` (expression objects/arrays only) and `hasOwn` |
| `Array` | `isArray` |

`Object` and `Array` themselves are not callable. `Number` is callable as the
standard conversion function. `Math.random()` uses JavaScript's standard
random number generator.

### Array methods

Arrays have `length`, numeric indexes and these pure methods only:

`at`, `concat`, `every`, `filter`, `find`, `findIndex`, `flat`, `includes`,
`indexOf`, `join`, `lastIndexOf`, `map`, `reduce`, `reduceRight`, `slice`,
`some`.

Callback methods pass `(value, index, array)` and callbacks are expression
functions. `includes` uses SameValueZero (`NaN` matches itself); `indexOf` uses
strict equality. Mutating methods such as `push`, `pop`, `splice`, `sort`,
`reverse` and `forEach` are unavailable.

### String methods

Strings have `length`, numeric indexes and these methods only:

`at`, `charAt`, `charCodeAt`, `codePointAt`, `concat`, `endsWith`, `includes`,
`indexOf`, `lastIndexOf`, `padEnd`, `padStart`, `repeat`, `replace`,
`replaceAll`, `slice`, `split`, `startsWith`, `substring`, `toLowerCase`,
`toUpperCase`, `trim`, `trimEnd`, `trimStart`.

`split` returns an expression array. `replace`/`replaceAll` accept primitive
search and replacement values only; function replacements are rejected.
Replacement expansion (`$&`, ``$` ``, `$'`, `$$`) is accounted for before the
native call, and string-producing methods are length-checked against
`maxStringLength`.

## Calculator component

`sample/js/calculator_translator.js` uses this evaluator when a segment has the
`calculator` recognizer tag:

- `calculator_translator/prefix`: trigger prefix, default `"="`.
- `calculator_translator/show_prefix`: whether the expression with the prefix
  removed is shown as the candidate `preedit`, default `false`.
- `calculator_translator/result_comment`: default `"计算"`.
- `calculator_translator/equation_comment`: default `"算式"`.
- `calculator_translator/error_comment`: default `"无法计算"`; errors use
  `${error_comment}：${message}`.

A successful expression yields the formatted result candidate with quality
`100000`, then an equation candidate `${source}=${result}`. A syntax, evaluation
or limit error yields one candidate echoing the source, with comment
`${error_comment}：${message}`.
Whitespace-only input after the prefix yields no candidates. The component leaves
candidate types to the default. Since this is JavaScript semantics,
`=1/0` produces `Infinity`, and `1 + "2"` produces `"12"`.

## Security notes

- Do not add `eval`, `Function` or host object escapes to this module. The
  interpreter only dispatches AST nodes it knows and properties on internal
  data or explicit whitelists.
- Keep `__proto__`, `constructor` and `prototype` forbidden in every property
  lookup and computed key path; never return host prototypes through
  callbacks.
- Convert host values in (`fromHostValue`) and expression values out
  (`toPublicValue`) so callers cannot reach internal namespace/method objects.
- Treat `constants` and `functions` as trusted script configuration. They can
  do anything the component script can do; only user-supplied *expressions*
  are constrained by the limits and whitelist.
- Add a test for every new built-in or syntax extension, including escape
  attempts, wrong argument types and limit boundaries.
