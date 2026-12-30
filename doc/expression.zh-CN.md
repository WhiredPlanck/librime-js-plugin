# 安全的 JavaScript 表达式求值

[English](expression.md) | 简体中文

`sample/js/utils/expression.js` 实现了 JavaScript 表达式的一个受限子集，供需要解析用户输入的计算器类翻译器参考。插件本身不提供 `eval`、`Function` 或字符串编译接口；这个模块作为普通组件脚本运行，权限与其他脚本相同。

```js
import { expression, formatValue } from "./utils/expression.js";

const evaluator = expression();
const value = evaluator.evaluate("2 * Math.sin(Math.PI / 2)");
formatValue(value); // "2"
```

解析器先构造不可变的 AST，再由解释器按固定白名单求值。表达式访问不到任何宿主 JavaScript 值、原型或函数。

## API

### `expression(options?)`

创建求值器。返回的对象已冻结，有两个方法：

- `evaluate(source)`：解析并求值 `source`，返回普通 JavaScript 值。
- `parse(source)`：解析一次，返回冻结的表达式句柄，句柄提供 `evaluate()`。重复调用会按相同限制重新求值，解析结果可以安全缓存。

每次求值都会新建作用域。全局作用域只包含下面的内置名称和传入的扩展。表达式内部的值使用私有包装；返回的数组、对象和函数都是新的普通副本，修改副本不会影响后续求值。

### `formatValue(value)`

把公开值格式化为候选项注释：

- 顶层字符串不加引号，数组或对象内部的字符串按 JSON 字符串加引号。
- 数字使用 JavaScript 的 `String(value)`（包括 `NaN`、`Infinity`、`-Infinity`）；`-0` 显示为 `"0"`。
- `null`、`undefined`、布尔值、数组和对象采用类似 JavaScript 的形式：`[1, "x"]`、`{ a: 1, "a-b": "x" }`；函数显示为 `[Function]`。
- 输出最多 4096 个字符，截断时以 `…` 结尾。嵌套深度达到 32 层时，数组显示为 `[Array]`，对象显示为 `[Object]`。

它只负责显示格式化，不是 JSON 序列化器。

### `options`

`expression` 只接受 `{ constants, functions, limits }`：

- `constants`：普通对象，创建求值器时复制进全局作用域。支持原始值、数组和普通对象；函数、symbol、BigInt、非普通对象和循环引用会抛出 `TypeError`。
- `functions`：由受信任宿主回调组成的普通对象。每次调用收到表达式参数的普通副本，返回值必须是受支持的普通值（原始值、数组、普通对象或 `undefined`）。返回函数、非普通对象、循环引用或其他不支持的值会抛出 `TypeError`；回调自己抛出的异常原样向外传递。表达式函数也可以作为参数传给宿主回调，例如 `apply(fn, value)`。
- `limits`：正整数，覆盖下面的默认值。未知的 option 或 limit 名称以及非法值会抛出 `TypeError`。

扩展名称必须是合法的 JavaScript 标识符，且不能是保留字、`undefined`、`eval`、`arguments`，也不能与内置名称冲突。

### 错误

- `SyntaxError`：语法错误或使用了不支持的语法。能定位时，`.position` 是从 0 开始的 UTF-16 源码下标。
- `ReferenceError`：未知标识符。表达式中没有隐式全局查找；与 JavaScript 一致，`typeof missingName` 返回 `"undefined"`，不会抛错。
- `TypeError`：操作数或属性类型不合法、访问被禁止的属性，或者扩展值不合法。
- `RangeError`：超过限制；`.limit` 给出触发的限制名称。

## 限制

| 限制 | 默认值 | 限制内容 |
| --- | ---: | --- |
| `maxSourceLength` | 512 | 分词前允许的源码长度 |
| `maxNodes` | 4096 | 解析生成的 AST 节点数 |
| `maxDepth` | 64 | 表达式和 AST 的嵌套解析深度（含括号） |
| `maxSteps` | 100000 | 求值节点、回调迭代以及数组和字符串操作的步骤数 |
| `maxCallDepth` | 64 | 表达式函数和宿主函数的嵌套调用深度 |
| `maxStringLength` | 4096 | 生成的字符串值或对象键长度 |
| `maxArrayLength` | 4096 | 数组元素、数组结果和对象属性数量 |

限制在解析和求值时执行，但不能代替针对不受信任负载的进程级资源限制。扩展属于受信任代码：宿主回调自身的计算量不受 `maxSteps` 约束，但回调同步调用表达式函数时，这些调用共享当前求值状态和限制。

## 支持的 JavaScript 子集

支持的语法和语义遵循 JavaScript：

- **字面量：**十进制数字（`1.5`、`.5`、`1.`、指数）、十六进制（`0x10`）、带 JavaScript 转义的单引号或双引号字符串（`\n`、`\t`、`\xHH`、`\uHHHH`、`\u{...}`）、布尔值、`null`、`undefined`、`NaN`、`Infinity`、数组字面量、对象字面量和箭头函数。
- **运算符：**成员访问 `.` / `[]`、调用 `()`、一元 `! + - typeof`、幂 `**`、乘除取余 `* / %`、加减 `+ -`、关系 `< <= > >=`、严格相等 `=== !==`、逻辑 `&& || ??`、条件 `? :`。
- **优先级：**与 JavaScript 一致。`**` 右结合；按 JavaScript 规则，`-2 ** 2` 是语法错误，应写成 `(-2) ** 2` 或 `-(2 ** 2)`。`??` 与 `&&`、`||` 混用时必须加括号。
- **算术：**原始值操作数遵循 JavaScript 的 `ToNumber` 和字符串拼接规则，除以零得到 `Infinity`，`%` 按 JavaScript 的余数规则计算。数组、对象和函数不会触发隐式 `valueOf`/`toString`；把它们用于算术、`Math` 函数或 `Number.parse*` 会抛出 `TypeError`。
- **相等与比较：**只支持严格相等 `===` 和 `!==`，`==`、`!=` 是语法错误。关系运算只接受两个数字或两个字符串，混合类型抛出 `TypeError`，不做隐式转换。
- **逻辑：**`&&`、`||`、`??` 会短路并返回操作数的值；真假判断遵循 JavaScript 规则。
- **数组与对象：**数组和对象字面量支持尾逗号。对象键可以是标识符、字符串、数字或计算属性 `[expr]`，计算键必须是原始值。不支持空位、展开、简写属性、getter/setter、模板字符串和正则表达式。
- **函数：**只支持简单标识符参数和表达式体的箭头函数，例如 `x => x * 2`、`(x, y) => x + y`。返回对象字面量时要加括号：`x => ({ value: x })`。不支持语句块函数体。函数是不透明值，不能读取其属性。
- **属性访问：**只能读取对象自有属性、数组的 `length` 和下标、字符串的 `length` 和下标，以及下面列出的白名单方法。不存在的属性返回 `undefined`。任何属性读写都拒绝 `__proto__`、`constructor` 和 `prototype`，只暴露显式的内置命名空间和方法。数字和布尔值不提供 `toFixed` 等原型方法，需要时先用 `String(...)` 或 `Number(...)` 转换。
- **标识符：**支持 JavaScript 标识符（包括 Unicode 标识符）。保留字、`undefined`、`eval` 和 `arguments` 不能用作扩展名或参数名。与严格模式模块一致，重复的箭头函数参数和遗留八进制字符串转义都是语法错误。

### 明确不支持

语句、声明、赋值、`var`/`let`/`const`、循环、`if`、代码块、`new`、`class`、`this`、`delete`、`void`、`in`、`instanceof`、对不受支持的宿主值使用 `typeof`、`function` 声明和表达式、可选链、展开和剩余参数、逗号表达式、位运算、`BigInt`、数字分隔符、宽松相等、getter/setter、`import`/`export`、注释、模板字符串、正则表达式、`eval`、`Function`、`Date`、`JSON`、定时器及宿主对象。不支持的语法抛出 `SyntaxError`，未知全局名称抛出 `ReferenceError`。

## 内置对象

全局作用域最初只包含这些名称：

| 名称 | 行为 |
| --- | --- |
| `undefined`、`NaN`、`Infinity` | JavaScript 值 |
| `Math` | 常量 `E`、`LN2`、`LN10`、`LOG2E`、`LOG10E`、`PI`、`SQRT1_2`、`SQRT2`；函数 `abs`、`acos`、`acosh`、`asin`、`asinh`、`atan`、`atan2`、`atanh`、`cbrt`、`ceil`、`clz32`、`cos`、`cosh`、`exp`、`expm1`、`floor`、`fround`、`hypot`、`imul`、`log`、`log10`、`log1p`、`log2`、`max`、`min`、`pow`、`random`、`round`、`sign`、`sin`、`sinh`、`sqrt`、`tan`、`tanh`、`trunc` |
| `Number` | 可调用 `Number(value)`；常量 `EPSILON`、`MAX_SAFE_INTEGER`、`MAX_VALUE`、`MIN_SAFE_INTEGER`、`MIN_VALUE`、`NaN`、`NEGATIVE_INFINITY`、`POSITIVE_INFINITY`；方法 `isFinite`、`isInteger`、`isNaN`、`isSafeInteger`、`parseFloat`、`parseInt` |
| `String(value)`、`Boolean(value)` | 原始值转换函数；`String` 和可调用的 `Number` 不接受非原始值 |
| `Object` | `keys`、`values`、`entries`（只用于表达式对象和数组）和 `hasOwn` |
| `Array` | `isArray` |

`Object` 和 `Array` 本身不可调用；`Number` 可以像标准转换函数一样调用。`Math.random()` 使用 JavaScript 标准随机数生成器。

### 数组方法

数组只有 `length`、数字下标和以下纯方法：

`at`、`concat`、`every`、`filter`、`find`、`findIndex`、`flat`、`includes`、`indexOf`、`join`、`lastIndexOf`、`map`、`reduce`、`reduceRight`、`slice`、`some`。

回调方法传入 `(value, index, array)`，回调必须是表达式函数。`includes` 使用 SameValueZero（`NaN` 等于自身），`indexOf` 使用严格相等。`push`、`pop`、`splice`、`sort`、`reverse` 和 `forEach` 等修改方法不可用。

### 字符串方法

字符串只有 `length`、数字下标和以下方法：

`at`、`charAt`、`charCodeAt`、`codePointAt`、`concat`、`endsWith`、`includes`、`indexOf`、`lastIndexOf`、`padEnd`、`padStart`、`repeat`、`replace`、`replaceAll`、`slice`、`split`、`startsWith`、`substring`、`toLowerCase`、`toUpperCase`、`trim`、`trimEnd`、`trimStart`。

`split` 返回表达式数组。`replace` 和 `replaceAll` 只接受原始查找值和替换值，不接受函数替换。调用原生方法前，解释器会先计算替换展开（`$&`、``$` ``、`$'`、`$$`）后的长度；会生成字符串的方法都按 `maxStringLength` 检查结果长度。

## 计算器组件

`sample/js/calculator_translator.js` 在分段带有 `calculator` recognizer 标签时使用这个求值器：

- `calculator_translator/prefix`：触发前缀，默认 `"="`。
- `calculator_translator/show_prefix`：是否把去掉前缀后的表达式放进候选项 `preedit`，默认 `false`。
- `calculator_translator/result_comment`：结果注释，默认 `"计算"`。
- `calculator_translator/equation_comment`：算式注释，默认 `"算式"`。
- `calculator_translator/error_comment`：错误注释前缀，默认 `"无法计算"`；错误注释格式为 `${error_comment}：${message}`。

表达式成功时生成两个候选项：质量为 `100000` 的结果，以及内容为 `${source}=${result}` 的算式。语法、求值或限制出错时，生成一个回显输入、带错误注释的候选项。前缀后只有空白时不生成候选项。组件不另设候选项类型，沿用默认值。按 JavaScript 语义，`=1/0` 的结果是 `Infinity`，`1 + "2"` 的结果是 `"12"`。

## 安全注意事项

- 不要向这个模块加入 `eval`、`Function` 或宿主对象逃逸。解释器只处理已知 AST 节点，并且只读取内部数据和显式白名单上的属性。
- 所有属性查找和计算键路径都必须拒绝 `__proto__`、`constructor` 和 `prototype`；回调也不能返回宿主原型。
- 宿主值进入解释器时转换（`fromHostValue`），表达式值离开时复制（`toPublicValue`），避免调用者接触内部命名空间或方法对象。
- 把 `constants` 和 `functions` 当作受信任的脚本配置：它们能执行组件脚本能做的所有事情。只有用户输入的表达式受限制和白名单约束。
- 每次新增内置成员或语法结构都要补测试，覆盖逃逸尝试、错误参数类型和限制边界。
