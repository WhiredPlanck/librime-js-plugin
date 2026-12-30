# 安全的 JavaScript 表达式求值

[English](expression.md) | 简体中文

`sample/js/utils/expression.js` 用于求值一个精简、纯函数的 JavaScript 表达式子集。它可作为计算器类翻译器的参考实现：用户输入必须解析求值，不能调用 `eval`、`Function` 或引擎的字符串编译接口。插件核心仍然不暴露 `eval`；这个模块运行在组件脚本中，拥有脚本正常的扩展权限。

```js
import { expression, formatValue } from "./utils/expression.js";

const evaluator = expression();
const value = evaluator.evaluate("2 * Math.sin(Math.PI / 2)");
formatValue(value); // "2"
```

解析器先生成不可变的 AST，再由解释器按固定白名单执行。表达式无法访问任何宿主 JavaScript 值、原型或函数。

## API

### `expression(options?)`

创建一个求值器，返回一个冻结对象，包含两个方法：

- `evaluate(source)`：解析并求值 `source`，返回普通 JavaScript 值。
- `parse(source)`：解析一次并返回冻结的表达式句柄，句柄有 `evaluate()`。重复调用会以相同限制重新求值，可以安全缓存已解析的表达式。

每次求值都使用新的作用域。全局作用域最初只包含下方内置名称和可选扩展。表达式值使用内部私有包装；返回的数组、对象和函数都是新的普通副本，修改它们不会影响后续求值。

### `formatValue(value)`

将公开值格式化为候选项注释：

- 顶层字符串不加引号，数组/对象内部的字符串按 JSON 字符串加引号。
- 数字使用 JavaScript `String(value)`（`NaN`、`Infinity`、`-Infinity`）；`-0` 显示为 `"0"`。
- `null`、`undefined`、布尔值、数组和对象采用类 JavaScript 形式：`[1, "x"]`、`{ a: 1, "a-b": "x" }`；函数显示为 `[Function]`。
- 输出上限 4096 个字符，截断时以 `…` 结尾。嵌套达到 32 层或更深时显示 `[Array]` 或 `[Object]`。

这是显示格式化器，不是 JSON 序列化器。

### `options`

`expression` 只接受 `{ constants, functions, limits }`：

- `constants`：普通对象，创建时复制进全局作用域。支持原始值、数组和普通对象；函数、symbol、BigInt、非普通对象和循环引用会抛出 `TypeError`。
- `functions`：受信任的宿主回调组成的普通对象。每次调用接收表达式参数的普通副本，必须返回受支持的普通值（原始值、数组、普通对象或 `undefined`）。返回函数、非普通对象、循环引用或不支持的值会抛出 `TypeError`；回调抛出的异常原样向外传递。支持宿主回调调用表达式函数（例如 `apply(fn, value)`）。
- `limits`：正整数，覆盖下方默认值。未知 option/limit 名和非法值会抛出 `TypeError`。

扩展名称必须是合法的 JavaScript 标识符，不能是保留字、`undefined`、`eval` 或 `arguments`，也不能与内置名称冲突。

### 错误

- `SyntaxError`：语法错误或不受支持的语法；`.position` 在可用时是 0 起始的 UTF-16 源码下标。
- `ReferenceError`：未知标识符；不存在隐式全局查找。与 JavaScript 一致，`typeof missingName` 返回 `"undefined"` 而不抛错。
- `TypeError`：非法操作数/属性类型、被禁止的属性，或非法扩展值。
- `RangeError`：超过限制；`.limit` 给出限制名称。

## 限制

| 限制 | 默认值 | 约束对象 |
| --- | ---: | --- |
| `maxSourceLength` | 512 | 分词前的源码字符数 |
| `maxNodes` | 4096 | 解析生成的 AST 节点数 |
| `maxDepth` | 64 | 表达式/AST 嵌套解析深度（包括括号） |
| `maxSteps` | 100000 | 求值节点、回调迭代及数组/字符串步骤 |
| `maxCallDepth` | 64 | 嵌套表达式和宿主函数调用深度 |
| `maxStringLength` | 4096 | 产生的字符串值或对象键长度 |
| `maxArrayLength` | 4096 | 数组元素、数组结果及对象属性数量 |

限制在解析和求值过程中执行，不能代替进程级资源限制。扩展必须是受信任的：宿主回调自身工作量不受 `maxSteps` 约束，但它同步调用的表达式函数共享当前求值状态与限制。

## 支持的 JavaScript 子集

支持部分的语法和语义遵循 JavaScript：

- **字面量：**十进制数字（`1.5`、`.5`、`1.`、指数）、十六进制（`0x10`）、带 JavaScript 转义的单/双引号字符串（`\n`、`\t`、`\xHH`、`\uHHHH`、`\u{...}`）、布尔值、`null`、`undefined`、`NaN`、`Infinity`、数组字面量、对象字面量、箭头函数。
- **运算符：**成员访问 `.` / `[]`、调用 `()`、一元 `! + - typeof`、幂 `**`、乘除取余 `* / %`、加减 `+ -`、关系 `< <= > >=`、严格相等 `=== !==`、逻辑 `&& || ! ??`、条件 `? :`。
- **优先级：**与 JavaScript 一致。`**` 右结合；`-2 ** 2` 按 JavaScript 规则是语法错误，应写 `(-2) ** 2` 或 `-(2 ** 2)`。`??` 与 `&&`/`||` 混用必须加括号。
- **算术：**原始操作数遵循 JavaScript 的 `ToNumber` 和字符串拼接规则，包括除以零得到 `Infinity`、`%` 为 JavaScript 余数。数组、对象、函数不会触发隐式 `valueOf`/`toString` 调用；用于算术、`Math` 函数或 `Number.parse*` 会抛出 `TypeError`。
- **相等与比较：**只有严格相等 `===` / `!==`；`==` / `!=` 是语法错误。关系运算只接受两个数字或两个字符串，混合类型抛出 `TypeError`，不做隐式转换。
- **逻辑：**`&&`、`||`、`??` 短路并返回操作数值；真假判断遵循 JavaScript 规则。
- **数组与对象：**数组/对象字面量支持尾逗号。对象键可为标识符、字符串、数字或计算属性 `[expr]`；计算键必须是原始值。不支持空位、展开、简写属性、getter/setter、模板字符串和正则表达式。
- **函数：**只支持简单标识符参数和表达式体的箭头函数：`x => x * 2`、`(x, y) => x + y`。返回对象字面量时需加括号：`x => ({ value: x })`。不支持语句块函数体。函数是不透明的，不能访问其属性。
- **属性访问：**对象自有属性、数组的 length/下标、字符串的 length/下标及下方白名单方法。不存在的属性返回 `undefined`。任何属性读取或写入都拒绝 `__proto__`、`constructor`、`prototype`；只暴露显式内置命名空间和方法。数字/布尔原始值的方法（如 `toFixed`）不提供；需要时用 `String(...)` 或 `Number(...)` 转换。
- **标识符：**支持 JavaScript 标识符（包括 Unicode 标识符）；保留字、`undefined`、`eval` 和 `arguments` 不能用作扩展名或参数名。与严格模式模块一致，重复的箭头函数参数和遗留八进制字符串转义是语法错误。

### 明确不支持

语句、声明、赋值、`var`/`let`/`const`、循环、`if`、代码块、`new`、`class`、`this`、`delete`、`void`、`in`、`instanceof`、`function` 声明/表达式、可选链、展开/剩余参数、逗号表达式、位运算、`BigInt`、数字分隔符、宽松相等、getter/setter、`import`/`export`、注释、模板字符串、正则表达式、`eval`、`Function`、`Date`、`JSON`、定时器及宿主对象。不支持的语法会抛出 `SyntaxError`；未知全局名称会抛出 `ReferenceError`。

## 内置对象

全局作用域最初只包含这些名称：

| 名称 | 行为 |
| --- | --- |
| `undefined`, `NaN`, `Infinity` | JavaScript 值 |
| `Math` | 常量 `E`、`LN2`、`LN10`、`LOG2E`、`LOG10E`、`PI`、`SQRT1_2`、`SQRT2`；函数 `abs`、`acos`、`acosh`、`asin`、`asinh`、`atan`、`atan2`、`atanh`、`cbrt`、`ceil`、`clz32`、`cos`、`cosh`、`exp`、`expm1`、`floor`、`fround`、`hypot`、`imul`、`log`、`log10`、`log1p`、`log2`、`max`、`min`、`pow`、`random`、`round`、`sign`、`sin`、`sinh`、`sqrt`、`tan`、`tanh`、`trunc` |
| `Number` | 可调用 `Number(value)`；常量 `EPSILON`、`MAX_SAFE_INTEGER`、`MAX_VALUE`、`MIN_SAFE_INTEGER`、`MIN_VALUE`、`NaN`、`NEGATIVE_INFINITY`、`POSITIVE_INFINITY`；`isFinite`、`isInteger`、`isNaN`、`isSafeInteger`、`parseFloat`、`parseInt` |
| `String(value)`, `Boolean(value)` | 原始值转换函数；`String` 和可调用的 `Number` 拒绝非原始值 |
| `Object` | `keys`、`values`、`entries`（仅表达式对象/数组）和 `hasOwn` |
| `Array` | `isArray` |

`Object`、`Array` 本身不可调用；`Number` 可按标准转换函数调用。`Math.random()` 使用 JavaScript 标准随机数生成器。

### 数组方法

数组只有 `length`、数字下标和以下纯方法：

`at`、`concat`、`every`、`filter`、`find`、`findIndex`、`flat`、`includes`、`indexOf`、`join`、`lastIndexOf`、`map`、`reduce`、`reduceRight`、`slice`、`some`。

回调方法传入 `(value, index, array)`，回调为表达式函数。`includes` 使用 SameValueZero（`NaN` 等于自身）；`indexOf` 使用严格相等。`push`、`pop`、`splice`、`sort`、`reverse` 和 `forEach` 等修改方法不可用。

### 字符串方法

字符串只有 `length`、数字下标和以下方法：

`at`、`charAt`、`charCodeAt`、`codePointAt`、`concat`、`endsWith`、`includes`、`indexOf`、`lastIndexOf`、`padEnd`、`padStart`、`repeat`、`replace`、`replaceAll`、`slice`、`split`、`startsWith`、`substring`、`toLowerCase`、`toUpperCase`、`trim`、`trimEnd`、`trimStart`。

`split` 返回表达式数组。`replace`/`replaceAll` 只接受原始查找值与替换值，拒绝函数替换。调用原生方法前会先计算替换展开（`$&`、``$` ``、`$'`、`$$`）后的长度，产生字符串的方法按 `maxStringLength` 检查长度。

## 计算器组件

`sample/js/calculator_translator.js` 在分段带有 `calculator` recognizer 标签时使用该求值器：

- `calculator_translator/prefix`：触发前缀，默认 `"="`。
- `calculator_translator/show_prefix`：是否把输入表达式作为候选项 `preedit`，默认 `false`。
- `calculator_translator/result_comment`：默认 `"计算"`。
- `calculator_translator/equation_comment`：默认 `"算式"`。
- `calculator_translator/error_comment`：默认 `"无法计算"`；错误注释格式为 `${error_comment}：${message}`。

表达式成功时产出一个质量 `100000` 的结果候选项及一个算式候选项 `${source}=${result}`；语法、求值或限制错误时产出一个回显输入并带错误注释的候选项。前缀后只有空白时不产生候选项。候选项类型留给组件默认值。按照 JavaScript 语义，`=1/0` 的结果是 `Infinity`，`1 + "2"` 的结果是 `"12"`。

## 安全注意事项

- 不要向本模块加入 `eval`、`Function` 或宿主对象逃逸。解释器只分发已知 AST 节点及内部数据/显式白名单上的属性。
- 所有属性查找和计算键路径都必须禁止 `__proto__`、`constructor` 和 `prototype`；不要通过回调返回宿主原型。
- 输入宿主值时转换（`fromHostValue`），输出表达式值时复制（`toPublicValue`），避免调用者接触内部命名空间/方法对象。
- `constants` 和 `functions` 视为受信任的脚本配置，它们能执行组件脚本能做的任何事情；只有用户输入的*表达式*受限制和白名单约束。
- 每个新增内置成员或语法扩展都要补测试，包括逃逸尝试、错误参数类型和限制边界。
