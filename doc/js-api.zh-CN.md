# JavaScript 组件 API

[English](js-api.md) | 简体中文

组件是 ES module。输入方案声明组件后，插件加载模块，调用相应处理函数，并传入普通数据或有明确有效期的视图。

本文描述 API v2，即 `rime.apiVersion === 2`。[`contrib/rime.d.ts`](../contrib/rime.d.ts) 为编辑器声明同一套接口。

## 先写一个组件

下面的模块导出 `create()`。工厂返回处理对象，`translate` 是同步生成器：

```js
export function create() {
  return {
    *translate(input, segment) {
      if (input !== "date") return;
      yield { text: "2026-01-01", comment: "date" };
    },
  };
}
```

在方案中声明：

```yaml
- js_translator@date_translator
```

组件也可以是直接导出处理函数的无状态模块：

```js
export function translate(input, segment) { /* ... */ }
```

`rime.js` 还可以承载多个组件。它的具名导出可以是工厂函数，也可以是处理对象：

```js
export function date_translator({ engine }) {
  return { translate(input, segment) { /* ... */ } };
}
```

如果模块导出 `create`，宿主调用它并把返回对象作为处理对象；否则使用模块命名空间本身。来自 `rime.js` 的函数导出也会按工厂调用。

## 运行时边界

插件内嵌 quickjs-ng 及其标准库模块。`std` 和 `os` 必须导入，不能当作全局变量：

```js
import * as std from "std";
```

`console` 始终可用，输出进入 Rime 日志。

语言基线是 ECMAScript 2026。模块、类、生成器、`Promise`、`WeakRef`、`FinalizationRegistry`、`Symbol.dispose`、`DisposableStack` 和 `using` 都在基线内。更新标准中的特性不属于组件契约，即使当前 quickjs-ng 已经实现也不要依赖。

当前构建缺少以下 API：

| 功能 | 当前替代方式 |
| --- | --- |
| `Intl` | 没有区域化格式化；使用 `Date` 和自己的辅助函数 |
| `Temporal` | 当前构建未实现；`Date` 是唯一日期类型 |
| `structuredClone` | 文档中的替代方式是 `JSON.parse(JSON.stringify(value))` |
| `AbortController` | 脚本无法观察取消 |

`Intl` 属于 ECMA-402，`Temporal` 属于 ES2026，但当前 quickjs-ng 尚未实现。组件如果会运行在其他宿主上，使用前应检测并回退到 `Date`。`structuredClone` 和 `AbortController` 是宿主 API，不是 ECMAScript 语言特性。`2026年12月7日` 这类中文日期格式可参考 [`sample/js/utils/date.js`](../sample/js/utils/date.js)。

宿主不会等待引擎任务队列排空，也不会等待处理函数的结果。因此：

- 处理函数必须是同步函数或同步生成器。
- `async` 处理函数不能工作。
- 处理函数返回的 `Promise` 不会被等待。

## 模块解析和实例别名

方案使用下面的形式声明组件：

```text
<class>@<specifier>
```

模块引用符可以是裸名称、显式路径，或 `module@alias`。

### 裸名称

裸名称按以下顺序查找：

1. `<user data>/js/<schema id>/<specifier>`，然后尝试加 `.js`，再尝试 `/index.js`。
2. `<shared data>/js/` 下同样的三种方案作用域形式。
3. `<user data>/js/<specifier>`，然后尝试 `.js` 和 `/index.js`。
4. `<shared data>/js/` 下同样的三种扁平形式。

文件都找不到时，裸名称会回退到用户目录、共享目录中 `rime.js` 的同名导出。

### 显式路径

路径中包含 `/` 时按显式路径处理，不使用方案作用域，也不回退到 `rime.js` 导出：

- 绝对路径按原样使用。
- `./`、`../` 先相对进程目录解析，再尝试 JS 根目录。
- 其他路径相对 JS 根目录解析。

模块内部的相对导入以发起导入的文件为基准：

```js
import { isoDate } from "./utils/date.js";
```

模块名会规范化。`./helper.js` 和 `./sub/../helper.js` 指向同一模块，共享模块状态。

### 模块标识和配置命名空间

解析产生两个名称：

- **模块标识 `name`**：解析路径相对 JS 根目录的形式。方案目录文件保留方案前缀，扁平文件保留文件名，显式路径去掉开头的 `./`、结尾的 `.js` 或 `/index`。越出根目录的路径只保留文件名。它用于 `create({ name })`、默认候选项 `type` 和日志标签。
- **配置命名空间 `namespace`**：显式实例别名；没有别名时等于模块标识。它用于 `create({ namespace })` 和配置路径前缀。

| `luna_pinyin` 方案中的引用 | 解析文件 | `name` | `namespace` |
| --- | --- | --- | --- |
| `date_translator` | `js/luna_pinyin/date_translator.js` | `luna_pinyin/date_translator` | 同 `name` |
| `date_translator`，只有扁平文件 | `js/date_translator.js` | `date_translator` | 同 `name` |
| `other/date_translator` | `js/other/date_translator.js` | `other/date_translator` | 同 `name` |
| `date_translator@luna_date` | `js/luna_pinyin/date_translator.js` | `luna_pinyin/date_translator` | `luna_date` |
| `./date.js` | `js/date.js` | `date` | 同 `name` |

第二个 `@` 填入 Rime 的别名位置，原样传给组件。模块路径中不能包含字面量 `@`。`/` 分隔路径，点号只是文件名字符。

Lua 的点号 `require` 名称、`*foo*bar` 表、前导 `*` 和 `*T`/`*F`/`*P` 角色后缀都不兼容。移植配置时应删除这些写法；组件类型已经由 `kind` 表示。

### 加载失败

模块无法加载或 `create()` 抛错时，组件被禁用。宿主记录一次包含脚本堆栈的错误，之后所有调用都采用对应处理函数的中性回退行为。

## 工厂收到的信息

```js
{
  engine: Engine,               // 创建此组件的引擎
  name: "luna_pinyin/date",     // 模块标识、日志标签和默认 type
  namespace: "luna_date",       // 配置节：实例别名或模块标识
  kind: "translator",           // translator、filter、segmentor 或 processor
}
```

读取自己的配置时使用 `namespace`：

```js
export function create({ engine, namespace }) {
    const config = engine.schema.config;
    const prefix = config.getString(`${namespace}/prefix`) ?? "=";
}
```

没有别名时，`name` 和 `namespace` 相同。同一模块的两个实例可以使用不同别名读取不同配置，同时共享模块顶层状态。

`engine` 带有 `context`、`schema` 和 `shared`。前两个没有别名路径。`engine.shared` 是无原型对象，供同一引擎的组件共享：

```js
engine.shared.superEnglish = { upper: new Set() };
```

它在该引擎最后一个组件销毁前有效，不持久化。每个组件收到的工厂信息对象是新建的，组件之间不共享这个参数对象。

## 处理函数和缺省行为

宿主按名称查找处理函数。处理函数可以省略；未提供不是错误，属性不是函数时也按未提供处理。

| 处理函数 | 未提供时的行为 |
| --- | --- |
| `create` | 使用模块命名空间作为处理对象 |
| `translate` | 不产生候选项，继续下一个翻译器 |
| `filter` | 原样传递上游候选序列 |
| `tagsMatch` | 读取 `<namespace>/tags`；没有列表时匹配所有分段 |
| `process` | 返回 `"noop"`，继续后续处理器 |
| `segment` | 继续分段器链 |
| `dispose` / `[Symbol.dispose]` | 宿主不代为释放资源 |

处理函数名拼错也会静默按缺失处理。为便于排查，组件加载时日志会列出实际提供的处理函数：

```text
js: 'drop_short_filter' provides: filter, tagsMatch
```

一个处理函数都没有时会记录警告。处理对象上的其他属性只是实例状态，宿主不会调用。

### 翻译器

```js
export function create() {
  return {
    *translate(input, segment) {
      if (input !== "date") return;
      yield { text: "2026-01-01", comment: "date" };
    },
  };
}
```

- `input` 是当前分段的文本。
- `segment` 是当前分段的可写视图。
- 返回任意候选项或字符串的可迭代对象。宿主逐项惰性读取，不需要一次生成完整结果集。
- 返回 `undefined` 或一项都不输出，表示没有候选项，继续下一个翻译器。
- Rime 提前停止读取时会关闭可迭代对象，例如菜单页已满或过滤器短路。生成器随后执行 `finally`，并清理 `using` 绑定。

如果翻译器在输出第一个候选项之前抛错，宿主返回空结果，下一个翻译器可以继续。如果已经输出候选项，已交付的部分保留，翻译器停止产出，Rime 不会改用另一个翻译器。

### 过滤器

```js
export function create() {
  return {
    tagsMatch(segment) {
      return segment.hasTag("abc");
    },
    *filter(translation) {
      for (const candidate of translation) {
        if (candidate.text.length > 1) yield candidate;
      }
    },
  };
}
```

- `tagsMatch(segment)` 可选。未提供时读取 `<namespace>/tags`，该列表只在组件创建时读取一次；没有列表则应用于所有分段。
- `filter(translation)` 收到上游候选视图的可迭代对象。
- 第二次遍历会接着读取尚未消费的候选项，不会从头开始。因此可以先预读或 `break`，再用第二个循环处理剩余部分，不会丢失或重复。
- 返回候选项或字符串的可迭代对象。原样输出上游项会保留其身份。
- 不提供 `filter` 或 `filter` 抛错时，上游原样保留，包括脚本已经读取的部分。
- 一项都不输出是合法结果，表示过滤掉全部候选项。

### 处理器

```js
export function create({ engine }) {
  const context = engine.context;
  return {
    process(key) {
      if (key.repr !== "F4") return "noop";
      const on = !context.getOption("simplified");
      context.setOption("simplified", on);
      return "accepted";
    },
  };
}
```

`key` 是 `KeyInfo`。返回值为：

| 返回值 | 行为 |
| --- | --- |
| `"accepted"` | 消费按键 |
| `"rejected"` | 把按键交还系统 |
| `"noop"` | 让后续处理器继续处理 |
| `undefined` | 等同于 `"noop"` |

其他值属于脚本错误，宿主记录后按 `"noop"` 处理。使用字符串结果可以让拼写错误显式失败，不会悄悄改变按键行为。

### 分段器

```js
export function create() {
  return {
    segment(segmentation) {
      const match = /^\d{4}-\d{2}-\d{2}/.exec(segmentation.input);
      if (!match) return;
      return {
        segments: [{ start: 0, end: match[0].length, tags: ["date"] }],
      };
    },
  };
}
```

`segmentation` 包含：

```js
{ input, segments, segment, currentStart, currentEnd }
```

`segments` 是分段视图数组，`segment` 是最后一个分段。

- 返回 `undefined` 表示没有修改。
- 返回对象的 `segments` 会被加入分段结果。每项可设置 `start`、`end`、`tags`；`start` 默认是当前起点，`end` 默认等于 `start`。
- 宿主添加每个分段前会回退到它的 `start`，与内置 matcher 一致。
- 分段不能从已确认位置之前开始，这类分段不会加入，也不会覆盖用户已经选择的文本。脚本不需要调用 `forward()` 或 `trim()`。
- 返回对象中的 `stop: true` 或直接返回 `false` 会终止本轮分段器链，后续分段器不再执行；`stop: false` 或省略 `stop` 则继续。Rime 通常会在分段边界前进时停止，因此多数组件不需要这个选项。

## 输出和改写候选项

来自 Rime 的候选项是视图；脚本新建的候选项是字符串或普通对象。两者的身份和学习行为不同。

### 候选项视图

视图表示 Rime 中的候选项，不是字段副本。字段定义在原型 getter 上：

```js
const { text, comment } = candidate;   // 可以
const copy = { ...candidate };         // {}，作为候选项输出会失败
```

- 解构和 `JSON.stringify` 可用。
- `Object.keys(view)` 返回空数组，`for...in` 不访问这些字段。
- 视图冻结，`candidate.comment = "x"` 会抛错。
- 展开后得到的普通对象没有 `text`，会终止本轮翻译，并在错误中提示修复方式。

修改字段使用 `with()`：

```js
yield candidate.with({ comment: "old" });
```

`with()` 返回保留同一候选项身份的新视图，只覆盖传入字段。可覆盖：

- `text`
- `comment`
- `type`
- `preedit`
- `quality`
- `start`
- `end`

`start`、`end` 是 `context.input` 中的 JavaScript 字符串索引。它们用于调整 Rime 排序候选项、关闭分段和安排上屏所用的范围，可以移动、扩展或缩小。值必须是位于字符边界上的整数，并满足 `0 <= start <= end <= context.input.length`，否则抛错。校验范围是整个输入，因此范围终点可以超过当前分段的终点；Rime 关闭分段时只会把分段裁剪到更短的候选项终点，不会扩大分段，所以候选项需要被选中时应让范围留在当前分段内。修改范围只改变外层视图：Rime 仍然从原始候选项学习和删除，因此学习保留原来的编码和身份。`genuine.start`、`genuine.end` 仍是原范围。视图的 `syllables` 会裁剪到新范围，`genuine.syllables` 保留 Rime 计算的边界。修改范围不会自动改动 `text`、`preedit` 或其他字段。

```js
const shown = candidate.with({
  end: candidate.end + 1,    // 覆盖整个分段，包括辅助码
  preedit: context.input,
});
```

用普通对象自带 `start`、`end` 输出时，仍会创建没有原身份的新候选项。

`type` 是当前类型，Rime 用它决定自动选择、标点、补全等行为。`source` 是产生候选项时的原始类型，只读：

```js
candidate.with({ type: "hint" }).source === "table"   // 如果原来是 table
```

`genuine` 去掉过滤器添加的包装，返回 Rime 实际用于学习的候选项。普通候选项的 `genuine` 是自身。`source` 和 `genuine` 只存在于视图上。

原生翻译器的 `query()` 或 `iterate()` 返回的候选视图还有 `queryRange`：产生该候选项的查询输入中的半开区间 `{ start, end }`，使用传入该调用的查询字符串的 JavaScript 字符串索引。它不是 `context.input` 的索引；当查询输入比组合输入更长，或查询分段从输入后部开始时，它可以与 `start`、`end` 不同。候选项的 `start`、`end` 仍会被限制在 `context.input` 内，而 `queryRange` 描述原生翻译器从自己的查询输入中消耗的部分。不是来自原生查询的视图，或者原生范围无法按字符边界落在查询输入内时，值为 `null`。

`queryRange` 只记录来源，不参与呈现：`with()` 即使覆盖 `start`、`end` 也保留它，`genuine` 返回具有相同来源信息的视图。查询输入和查询分段起点在查询开始时保存，因此 `query()` 返回或迭代器关闭后该范围仍可使用。`queryRange` 不会进入 `toJSON()`，普通候选对象也不能设置它。可以用它配合查询字符串截取消耗的代理编码或辅助码，在调用 `candidate.with({ quality })` 前自行计算补偿；`quality` 不会自动修正。它不改变 `syllables`，后者始终使用 `context.input` 索引。

`kind` 是 Rime 原生候选项的具体类别：`"sentence"`、`"phrase"`、`"simple"`、`"shadow"`、`"uniquified"` 或 `"other"`。它不同于可改写的类型标签 `type`。`with()` 产生 shadow 视图，因此 `rewritten.kind` 为 `"shadow"`，而 `rewritten.genuine.kind` 仍是底下的原生类别。`kind` 不进入 `toJSON()`。

当候选项的 genuine 原生对象是 `Phrase`（包括继承自 `Phrase` 的 `Sentence`）时，`phrase` 是冻结的 `{ language, weight, commitCount }` 对象，否则为 `null`。`language` 是短语语言名或 `null`；`weight` 是 `DictEntry::weight`，与候选项 `quality` 独立；`commitCount` 是学习提交次数。过滤器 shadow 的 `phrase` 为 `null`，`genuine.phrase` 保留元数据。它不进入 `toJSON()`。短语的音节通过 `dictionary().decode(candidate)` 读取。

JSON 往返或手工构造的普通对象没有来源信息，输出时会生成新候选项，不参与原候选项的学习。

### 普通候选项

```js
yield "拼";
yield {
  text: "拼",
  comment: "pīn",          // 可选
  preedit: "pin",          // 可选
  quality: 100000,         // 可选，越大越靠前
  type: "completion",      // 可选，默认是组件标识
  start, end,              // 可选，默认是当前分段范围
};
```

字段表：

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `text` | string | 普通对象必填 |
| `comment` | string | 可选 |
| `preedit` | string | 可选 |
| `quality` | number | 越大排序越靠前 |
| `type` | string | Rime 用来决定行为的类型 |
| `start`、`end` | number | 输入范围，使用 JavaScript 字符串索引 |
| `syllables` | `{ start, end }[]` 或 `null` | 仅视图；Rime 为此候选项计算的音节边界 |
| `source` | string | 仅视图；产生时的类型 |
| `genuine` | candidate view | 仅视图；包装下的原始候选项 |
| `kind` | `"sentence"`、`"phrase"`、`"simple"`、`"shadow"`、`"uniquified"` 或 `"other"` | 仅视图；原生候选项的具体类别 |
| `phrase` | `{ language, weight, commitCount }` 或 `null` | 仅视图；genuine 原生 `Phrase` 的只读元数据 |
| `queryRange` | `{ start, end }` 或 `null` | 仅视图；产生候选项的原生查询输入中的半开区间 |

`syllables` 是副本。每项都是 `context.input` 中的半开区间，与 `start`、`end` 使用同一坐标系。不是 Rime 短语的候选项有一个覆盖自身范围的区间；`null` 表示 Rime 没有对应 syllabifier，边界未知，不是“没有音节”。`with()` 修改范围后，短语候选项的音节区间保留原内部边界并裁剪到新范围；非短语候选项得到一个覆盖新范围的区间。`genuine.syllables` 保持 Rime 原来的计算结果。

### 可学习候选项

脚本自己生成词条时，也可以通过 Rime 原生学习机制记住它：

```js
import { userDictionary } from "rime";

export function create({ engine }) {
    const user = userDictionary(engine, { namespace: "english" });
    return {
        *translate(input) {
            yield user.candidate({
                text: input,
                customCode: `${input.toLowerCase()} `,
                preedit: input,
                type: "english",
            });
        },
    };
}
```

`userDictionary().candidate(spec)` 返回不透明且冻结的输出，绑定到句柄对应词典的语言。它不是候选视图，没有可读字段，应在翻译器或过滤器中输出。Rime 会把它转成原生 `Phrase`，所以分段上屏时会通过正常用户词典事务学习该词条，删除候选项会移除它，上屏后按 Backspace 可以撤销学习，也会遵守 `private_mode`。

方案中必须存在能记住该语言的原生组件，例如方案自己的 `table_translator` 或 `script_translator`；只打开用户词典句柄不会注册学习组件。应使用 `engine`/`namespace` 形式打开方案的学习词典，并把句柄保存在 `create()` 中。

`spec` 的可选字段和默认值与普通候选项相同，学习相关字段如下：

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `text` | string | 必填 |
| `customCode` | string | 必填且非空；Rime 保存这个编码，需要时自动补尾随空格 |
| `comment`、`preedit`、`type` | string | 可选 |
| `quality` | number | 可选 |
| `weight` | number | 可选；`DictEntry::weight`，默认 `0` |
| `commitCount` | number | 可选非负整数；词条提交次数，默认 `0` |
| `start`、`end` | number | 可选；`context.input` 中的 JavaScript 字符串索引 |

`table_translator` 直接保存 `customCode`。`script_translator` 不使用逐元素的自定义编码，它按聚合的音节编码学习；因此使用该翻译器时，`customCode` 必须是由空格分隔、且存在于方案词典中的音节，插件会把它们转换成词典的音节 ID。包含未知音节时聚合编码为空，不会学习。

展开或序列化该输出会得到 `{}`，再输出这个副本会因无法转换候选项而失败。应直接输出原值。输出后，下游过滤器收到的是普通候选视图；`candidate.with()` 可以修改呈现字段，同时保留原始短语及其学习数据。

### 原生短语候选项

`dictionary(engine, { namespace }).candidate(spec)` 和 `dictionary(name).candidate(spec)` 构造与 `userDictionary().candidate(spec)` 同类的输出，但绑定到词典语言。它可以从翻译器或过滤器输出，生成原生 `Phrase`，默认不触发学习；方案中存在记忆组件时仍可能在上屏时学习。

- `engine`/`namespace` 形式的语言解析遵循 Rime `Memory`：`<namespace>/enable_user_dict` 为真（默认）时使用 `<namespace>/user_dict`，否则使用 `<namespace>/dictionary` 的点号前语言部分。
- `name` 形式的语言是名称点号前的部分。
- 必须提供 `text`，以及 `spellings` 或 `customCode` 至少一个。
- `spellings` 是词典规范音节数组；每项必须是非空、不含空白且存在于词典中的字符串。宿主把它们编码进 `DictEntry::code`。
- `customCode` 是 Rime 保存的用户编码，写入 `DictEntry::custom_code`。没有 `spellings` 时，宿主也会尽量把 `customCode` 编码进 `DictEntry::code`（例如空格分隔的音节编码）；未知编码仍可生成词典编码为空的短语，供只需要自定义编码学习的组件使用。
- `comment`、`preedit`、`type`、`quality`、`weight`、`commitCount`、`start`、`end` 可选，默认值同上。`weight` 是 `DictEntry::weight`，与候选项 `quality` 独立。

```js
const phrase = dict.candidate({
    text: "你好",
    spellings: ["ni", "hao"],
    preedit: "ni hao",
    weight: entry.weight,
    type: "phrase",
    start: candidate.start,
    end: candidate.end,
});
```

`dictionary().decode(candidate)` 读取候选视图中 genuine 原生 `Phrase`（含 `Sentence`）的编码，用当前词典解码成新的音节数组 `string[]`；候选项不是原生短语或编码无法解码时返回 `null`。音节字母表必须与用于解码的词典一致。修改返回的数组不会影响候选项。

### 视图有效期

候选视图在产生它的调用期间有效；从候选序列读取的视图，在对应候选序列有效期内可用。过期访问会抛错，不会读取已释放状态。

跨序列化边界后得到的只是普通数据。普通数据可以生成新候选项，但不能恢复原身份。

## 分段、组合与字符串索引

### 当前分段

`context.segment` 是当前调用的分段。翻译器、过滤器和分段器收到的 `segment` 参数指向同一对象，通过任一路径写入都会修改同一分段。

| 成员 | 访问方式 |
| --- | --- |
| `start`、`end`、`length`、`status`、`selectedIndex`、`prompt` | 可读 |
| `selectedCandidate` | `selectedIndex` 处的现有候选视图或 `null`；读取前会准备菜单 |
| `getCandidateAt(index)` | 指定位置的现有候选视图或 `null`；读取前会准备菜单 |
| `tags` | 只读数组，每次重新构造 |
| `hasTag(tag)`、`addTag(tag)`、`removeTag(tag)` | 读取或修改实际标签集合 |
| `setPrompt(text)` | 修改分段提示 |
| `setStatus(name)` | 设置分段状态 |

`setStatus` 的合法值是 `"void"`、`"guess"`、`"selected"`、`"confirmed"`。

`selectedCandidate` 和 `getCandidateAt()` 返回带当前分段有效期的实时候选视图。没有菜单、索引越界或分段为 void 时返回 `null`。它们可以读取之前各分段的选择；`context.getSelectedCandidate()` 只读取末段。

写入会影响本轮后续处理。分段视图只在产生它的调用期间有效，之后使用会抛错。

不在组件调用期间读取 `context.segment` 时，得到组合的最后一个分段；没有分段时为 `null`。

### 整个组合

`context.composition` 是实时分段结果的只读视图：

| 成员 | 含义 |
| --- | --- |
| `segments` | 实时分段视图数组 |
| `back` | 最后一个分段视图或 `null` |
| `empty` | 是否为空 |
| `currentStart`、`currentEnd` | 当前范围的 JavaScript 字符串索引 |
| `syllables` | 已选候选项边界与分段边界按顺序合并的 `{ start, end }[]` |
| `hasFinishedComposition()` | Rime 对组合是否结束的判断 |

`back` 和 `empty` 是属性，`hasFinishedComposition()` 是方法。组合对象本身只读，但其中的分段仍是上文所述的可写视图。视图在产生它的调用期间有效。

`syllables` 是普通数组副本。已选择 Rime 短语的分段提供短语音节边界，每个分段也提供自己的起止边界。它对应 librime-lua 的 `Composition:spans()`，可用于在第 N 个音节处截断部分上屏；脚本不会持有 Rime 的 `Spans` 或 `Phrase`。

### 坐标系

`start`、`end`、`length`、`context.caretPos`、`context.confirmedPos` 都是 JavaScript 字符串 `context.input` 的索引，与 `.length`、`.slice()`、`.indexOf()` 对齐。

Rime 内部保存 UTF-8 字节偏移，宿主在边界转换。候选范围、`getPreedit()`、分段器返回的分段和音节边界也使用相同规则。候选项范围覆盖和可学习候选项的范围必须落在字符边界上；落在代理对内部的索引会抛错。

## 配置、方案和引擎

### `Schema`

| 成员 | 类型 |
| --- | --- |
| `schemaId`、`schemaName` | string |
| `selectKeys` | string，可写；设置 Rime 选择键 |
| `pageSize`、`pageDownCycle` | number |
| `config` | `Config` |

在 `engine.schema` 上，`selectKeys` 是实时的，其余字段是快照。`schema(id)` 返回独立快照，不影响引擎：

```js
const defaults = schema(".default");
const firstSchema = defaults?.config.getString("schema_list/@0/schema");
```

以 `.` 开头的标识读取已部署的顶层配置，因此 `".default"` 读取 `default.yaml`。方案标识按原样返回；缺少 `schema/name` 时 `schemaName` 回退为标识，缺少 `menu/page_size` 或该值不是正数时 `pageSize` 回退为 `5`。返回 `null` 表示已部署配置缺失或无法读取。配置是深拷贝，不跟踪后续部署、选项变化或 `applySchema()`；修改快照只影响快照本身。

### `Config`

配置路径用 `/` 分隔，例如 `"menu/page_size"`。

| 方法 | 结果 |
| --- | --- |
| `get(path)` | boolean、number、string、array、object、`null`；路径不存在时为 `undefined` |
| `set(path, value)` | boolean；写入 boolean、number、string、array、object 或 `null` |
| `getBool(path)`、`getInt(path)`、`getDouble(path)`、`getString(path)` | 对应值或 `undefined` |
| `getListSize(path)` | number |
| `isNull(path)`、`isValue(path)`、`isList(path)`、`isMap(path)` | boolean |
| `setBool(path, v)`、`setInt(path, v)`、`setDouble(path, v)`、`setString(path, v)` | boolean |

读取标量时会转换类型：`true`、`false` 转为布尔值，数字仍为数字，其他值转为字符串。`"0012"` 保留前导零，仍是字符串。空值读作 `null`；列表和映射分别递归转为数组和对象。

如果按键名或按键序列在配置中写成裸数字，读取时会成为 number。需要准确保留文本时使用 `getString`。

列表项的规范路径是 `@0`、`@1` 等。Rime 的类型化 getter 只接受这种写法；`get()` 还接受裸整数：

```js
config.getString("key_binder/bindings/@0/accept");  // 规范形式
config.get("key_binder/bindings/0/accept");         // 同一项
```

列表中的映射可以一次读出：

```js
const bindings = config.get("key_binder/bindings");   // 映射数组
const accept = config.getString("key_binder/bindings/@0/accept");
```

写入只改变内存中的配置，不写回磁盘。方案和引擎配置不提供保存方法：部署和重载由 Rime 负责，组件不能请求保存这些配置文件。组件自己管理的 YAML 文件应使用 `configFile()` 句柄显式保存。

### `ConfigFile`

`configFile(file)` 把 YAML 配置文件打开为 `ConfigFile`。它继承 `Config` 的全部方法，并增加：

| 方法 | 结果 |
| --- | --- |
| `save()` | boolean；将当前值写回文件 |

相对路径在 `<userDataDir>/` 下解析；绝对路径按原样使用，不查找共享数据目录。文件不存在时从空配置开始，已有文件不是合法 YAML 时抛错。`save()` 先写入同目录临时文件再替换目标；父目录缺失等 I/O 失败返回 `false`。句柄保留内存中的值；要看到其他句柄或进程写入的内容，应重新打开文件。只读读取 `installation.yaml` 仍使用 `getInstallationId()`。

```js
const preferences = configFile("preferences.yaml");
const previous = preferences.getBool("show_preview") ?? true;
preferences.setBool("show_preview", !previous);
preferences.save();
```

### `Engine`

| 成员 | 结果 |
| --- | --- |
| `context`、`schema`、`shared` | 引擎上下文、方案和组件共享对象 |
| `applySchema(id)` | 切换到另一方案 |
| `commitText(text)` | 直接上屏文本 |
| `processKey(repr)` | boolean；把按键重新送入引擎 |
| `processor(name, { namespace })` | 创建绑定当前方案和命名空间的原生 `Processor` |
| `translator(name, { namespace })` | 创建绑定当前方案和命名空间的原生 `Translator` |

`processKey()` 注入的按键会重新经过处理器链，包括当前处理器。组件回注按键时必须忽略自己注入的按键：

```js
let sending = false;
process(key) {
    if (sending) return "noop";
    sending = true;
    try { engine.processKey("Down"); } finally { sending = false; }
    return "accepted";
}
```

### 原生 `Processor`

`engine.processor(name)` 按名称从 Rime 的组件注册表查找并创建处理器，绑定当前方案和可选的 `namespace`（默认 `""`）。它可以创建 Rime 内置处理器（例如 `selector`、`ascii_composer`、`speller`），也可以创建由其他已加载 Rime 模块注册的 Processor，包括外部原生插件；组件不必出现在 `engine/processors` 中。返回对象不会自动加入引擎处理器链，需要由脚本持有并调用：

```js
const selector = engine.processor("selector");
schema.selectKeys = "12345";
const result = selector.process(parseKey("2"));  // "accepted"
```

| 方法 | 结果 |
| --- | --- |
| `process(key)` | `"accepted"`、`"rejected"` 或 `"noop"` |

`key` 可以是 `KeyInfo`，也可以是 `"Control+j"` 这样的 `repr` 字符串。调用同步完成，选择、上屏和输入修改立即可见。原生组件读取的配置路径和选项与位于处理器链中时相同。

这个接口适合在 Rime 原生按键处理之外增加少量规则，不要用它重建 `Context` 已有的能力。

插件只查找已经注册到 Rime 的组件，不会加载或附带原生模块。外部模块是否可用、如何加载以及 ABI 是否兼容，由 Rime 和运行平台决定（见 [Windows ABI](windows-abi.zh-CN.md)）。

### 原生 `Translator`

`engine.translator(name)` 按名称从 Rime 的组件注册表查找并创建翻译器，绑定当前方案和可选的 `namespace`（默认 `""`）。它可以创建 Rime 内置翻译器（例如 `script_translator`、`table_translator`），也可以创建由其他已加载 Rime 模块注册的 Translator；组件不必出现在 `engine/translators` 中。读取的 `<namespace>/dictionary`、prism、packs、用户词典和选项，与位于引擎链中时相同。

| 方法 | 结果 |
| --- | --- |
| `query(input, segment?, limit?)` | `Candidate[]`，最多 `limit` 项，默认 `1000` |
| `iterate(input, segment?, limit?)` | 惰性 `IterableIterator<Candidate>`，最多 `limit` 项，默认直到耗尽 |

原生翻译器使用分段的起止位置或标签时，应传入实时分段：

```js
const custom = engine.translator("script_translator",
                                 { namespace: "custom_phrase" });
for (const candidate of custom.iterate(input, segment)) {
    yield candidate;
}
```

候选项范围始终使用 `context.input` 索引，即使 `input` 只查询组合输入的一部分。`query()` 和 `iterate()` 产生的候选视图还提供 `queryRange`，即产生该候选项的查询输入中的半开区间，并由 `with()` 和 `genuine` 保留；见[候选项视图](#候选项视图)。

`query()` 返回快照。所有候选项在 `query()` 返回前已经生成，视图在调用后仍有效；后续查询不会使前一次结果失效。结果很小或本来就需要全部候选项时使用它。

`iterate()` 在调用时开始原生查询，但每次 `next()` 只拉取一个候选项。跳出 `for...of` 或调用 `iterator.return()` 会立即释放原生翻译对象；之后 `next()` 返回 `{ done: true }`。省略 `limit` 时一直运行到翻译器耗尽，不复用 `query()` 默认的 1,000 项上限。正的 `limit` 在达到数量后停止；零或负数不产生候选项。迭代器只能遍历一次，`[Symbol.iterator]()` 返回自身。它产生的候选项视图在关闭后仍有效，与 `query()` 的结果一致。

尚未结束的迭代器绑定到创建翻译器句柄的组件。组件销毁后，`next()` 会抛错，不会访问已释放的原生翻译器；`return()` 仍可关闭迭代器。

## 读取和修改输入组合

### `Context` 读取属性

属性在每次访问时读取：

| 属性 | 类型和含义 |
| --- | --- |
| `input` | string，完整组合输入 |
| `caretPos` | number |
| `confirmedPos` | number，已确认前缀终点 |
| `segments` | 分段视图数组 |
| `segment` | 当前或最后一个分段视图，或 `null` |
| `composition` | 整个组合的只读视图 |
| `commitHistory` | `{ type, text }[]`，从旧到新，最多 20 项 |
| `options`、`properties` | 复制得到的只读对象 |

读取方法：

| 方法 | 结果 |
| --- | --- |
| `getCommitText()`、`getScriptText()` | string |
| `getPreedit()` | `{ text, caretPos, selStart, selEnd }` |
| `getCandidatePreview()` | `{ textBeforeSelection, selectedText, textAfterSelection }` |
| `getSelectedCandidate()` | 普通候选对象或 `null` |
| `isComposing()`、`hasMenu()` | boolean |
| `getOption(name)` | boolean |
| `getProperty(name)` | string |

当前分段的候选项通过 `context.segment.getCandidateAt(index)` 读取；组合是否结束通过 `context.composition.hasFinishedComposition()` 判断。

`confirmedPos` 是最后一个状态为 `selected` 或 `confirmed` 的分段终点，没有则为 `0`。遍历 `segments` 可以得到相同结果：

```js
let confirmed = 0;
for (const segment of context.segments) {
    if (segment.status !== "guess" && segment.status !== "void") {
        confirmed = segment.end;
    }
}
// confirmed === context.confirmedPos
```

处理器可以在 Rime 编辑器判断组合结束前，把 `confirmed` 分段改回 `selected`，让刚生成的句子继续可编辑。完整示例见 `sample/js/confirmed_prefix.js`。

`reopenPreviousSegment()` 不是撤销确认。它重新打开 Rime 为待处理输入保留的末尾空分段。

### 普通组合操作

以下操作可以从任何组件入口调用：

| 方法 | 结果 | 说明 |
| --- | --- | --- |
| `commit()` | boolean | |
| `pushInput(text)`、`popInput(count = 1)`、`deleteInput(count = 1)` | boolean | |
| `clear()` | 无返回值 | |
| `select(index)`、`highlight(index)` | boolean | |
| `deleteCandidate(index)` | boolean | 该位置没有候选项时为 `false`；否则只更新选择并发出删除信号 |
| `confirmCurrentSelection()`、`deleteCurrentSelection()` | boolean | 当前选择没有候选项时，删除形式返回 `false` |
| `beginEditing()` | 无返回值 | |
| `clearTransientOptions()` | 无返回值 | |
| `setOption(name, on)`、`setProperty(name, value)` | 无返回值 | 可能重新计算组合 |

其中一些操作会重新运行过滤器并开始新一轮组合，因此与单纯读取分开列出。

`select(index)` 选择末段的候选项并发出 `select`。`highlight(index)` 只移动当前选择：索引会裁剪到可用候选项范围，索引未变化或没有菜单时返回 `false`，并发出 `update` 而不是 `select`，也不改变分段状态。过滤器重排候选项后需要移动选择时，可在 `refreshNonConfirmedComposition()` 之后调用 `highlight()`。

### 仅处理器或选项/属性后回调可用

以下方法只能从处理器或 `{ order: "after" }` 的选项/属性回调调用：

| 方法 | 结果 | 说明 |
| --- | --- | --- |
| `refreshNonConfirmedComposition()` | boolean | 同步重新计算组合 |
| `clearNonConfirmedComposition()` | boolean | 丢弃未确认分段 |

从翻译器、过滤器、分段器或 `{ order: "before" }` 的选项/属性回调调用会抛错：

```text
"<name> is only available to a processor or an after option/property callback"
```

过滤器不能在正在过滤的轮次中重新计算。选项或属性的 `after` 回调可以刷新一次，让菜单跟随新选项，例如按选项切换字符集的过滤器。`before` 回调在 Rime 更新组件条件之前运行，`update` 回调已经运行在 `Compose` 内，两者都不属于允许的调用边界。

### 仅处理器或选择后回调可用

| 方法 | 结果 |
| --- | --- |
| `setInput(text)` | 无返回值 |

从其他入口调用会抛错：

```text
"setInput is only available to a processor or an after-select callback"
```

默认情况下，`select` 回调在 Rime 处理完选择之后运行，详见[事件订阅](#事件订阅)。此时改写输入会同步开始新的组合（触发 `update`），所以只允许在 Rime 结束选择处理后调用，不允许在 `{ order: "before" }` 回调或由此触发的 `update` 回调中调用。例如在选定候选项后去掉输入中的辅助码，就依赖这个边界。

### 仅处理器可用

| 方法 | 结果 |
| --- | --- |
| `setCaretPos(pos)` | 无返回值 |
| `clearPreviousSegment()` | 无返回值 |
| `reopenPreviousSegment()` | boolean |
| `reopenPreviousSelection()` | boolean |
| `abortComposition()` | 无返回值 |

从其他入口调用会抛错：

```text
"<name> is only available to a processor"
```

### 仅提交回调可用

| 方法 | 结果 |
| --- | --- |
| `showOnEmpty(tags?)` | 无返回值 |

`showOnEmpty(tags?)` 在提交后的下一次组合更新中请求插入一个零长度占位分段。`tags` 可选；如果提供，必须是由非空字符串组成的数组。宿主总会加上保留标签 `placeholder`。提交触发的更新到来时，只有输入仍为空，宿主才会在 Rime 重新计算组合之前插入分段；如果输入先到了，请求会被丢弃。同一次提交中的多次调用会合并标签。

这不是 Rime 原生 API。没有分段时，Rime 会跳过分段器并裁掉空分段，翻译器无法为空输入产生候选。当翻译器会响应某个标签时，在 `commit` 回调中这样请求：

```js
context.on("commit", () => {
    context.showOnEmpty(["prediction"]);
});

// 翻译器中：
if (input === "" && segment.hasTag("prediction")) {
    yield { text: "next" };
}
```

用自定义标签筛选翻译器、过滤器和处理器；分段由保留的 `placeholder` 标签标识。正常输入会经由分段器替换占位分段，`clear()` 或 `abortComposition()` 会移除它。只有翻译器会为其中某个标签产出候选时才调用；否则空组合里会留下一个占位分段。在 `commit` 回调之外调用会抛错：

```text
"showOnEmpty is only available in a commit callback"
```

无效的 `tags` 会抛出 `TypeError`。

## 事件订阅

使用 `context.on(name, callback, options?)`：

```js
const subscription = context.on("commit", () => { /* ... */ });
const beforeSelect =
    context.on("select", () => { /* ... */ }, { order: "before" });
subscription.off();
```

| 事件 | 回调参数 |
| --- | --- |
| `commit`、`update`、`select`、`delete`、`abort` | 无 |
| `optionUpdate`、`propertyUpdate` | 选项或属性名称 |
| `unhandledKey` | `KeyInfo` |

`options` 是可选的：

| 选项 | 类型 | 含义 |
| --- | --- | --- |
| `order` | `"before"` 或 `"after"` | 相对 Rime 自身事件处理器的执行时机，默认 `"after"` |

- 默认的 `"after"` 在 Rime 处理该事件之后运行，保持不传选项时的原有行为；`"before"` 在 Rime 之前运行。
- 同一阶段内按订阅顺序执行。所有 `before` 回调都在 Rime 自身处理器之前，所有 `after` 回调都在其后，与订阅先后无关。
- `select` 的 `"before"` 回调中，分段仍处于 `selected`，Rime 尚未关闭、确认或推进组合；`"after"` 阶段看到的是 Rime 处理后的组合，因此可以调用 `setInput()`（见上文权限）。
- `"after"` 是相对于 `context` 上 Rime 自身的事件处理器而言，不保证所有内置组件都已经运行。各组件按创建顺序订阅同一信号；在原生 `Memory` 翻译器之前创建的处理器，可能在原生翻译器更新用户词典之前收到 `commit` 或 `delete`。
- `optionUpdate`、`propertyUpdate` 的 `before` 回调在 Rime 更新组件条件之前运行，不能调用 `refreshNonConfirmedComposition()` 或 `clearNonConfirmedComposition()`。
- 未知事件名会抛错；`options` 不是对象，或 `order` 不是 `"before"`、`"after"` 时会抛出 `TypeError`。

`ContextEventMap`、`ContextEvent` 和 `ContextEventOptions` 是类型导出，分别描述事件回调签名、事件名联合类型和选项对象。运行时事件仍使用字符串：

```ts
import type {
  Context,
  ContextEvent,
  ContextEventMap,
  ContextEventOptions,
} from "rime";

function once<E extends ContextEvent>(
  context: Context,
  event: E,
  callback: ContextEventMap[E],
  options?: ContextEventOptions,
) {
  const subscription = context.on(event, callback, options);
  // 稍后释放
  return subscription;
}
```

- 组件销毁时自动取消订阅，无论是否调用过 `off()`。
- 可以在 `create()` 或任何处理函数中订阅，包括候选序列正在被读取时。
- 回调抛错会记录并吞掉，不能让脚本异常穿过 Rime 的 C++ 栈。
- `update` 回调在 `Compose` 期间运行，应按可重入处理。
- 没有 `Connection`，也不能脱离组件订阅。

## `rime` 模块

```js
import { Context, Config, Schema, Engine } from "rime";
```

这些构造函数用于 `instanceof`，脚本不能自行创建实例，所有对象由宿主持有。模块也以同样方式导出 `Candidate`、`Segment`、`Composition`、`Subscription`、`Reverse`、`Store`、`ComponentData`、`Processor`、`Translator`、`Dictionary`、`UserDictionary`、`Projection`、`Opencc` 和 `ConfigFile`。

其他导出：

| 导出 | 类型 | 含义 |
| --- | --- | --- |
| `apiVersion` | number | 当前契约版本，为 `2` |
| `version` | string | librime 版本 |
| `userDataDir`、`sharedDataDir` | string | Rime 正在使用的数据目录 |
| `userId`、`syncDir` | string | 用户 ID 和同步目录；来自 rime deployer 的启动快照 |
| `getInstallationId()` | `string` 或 `null` | 每次调用重新读取 `<userDataDir>/installation.yaml` 中的 `installation_id` |
| `distribution` | `{ name, codeName, version }` | 当前发行版 |
| `KeyModifier` | 修饰键位掩码对象 | 与 `KeyInfo.modifier` 配合 |
| `parseKey(text)` | `KeyInfo` 或 `null` | 按 Rime 规则解析按键 |
| `parseSequence(text)` | `KeyInfo[]` 或 `null` | 按 Rime 规则解析按键序列 |
| `reverse(name)` | `Reverse` | 打开反查词典 |
| `reverseFile(file)` | `Reverse` | 从数据文件打开反查词典 |
| `store(name)` | `Store` | 打开组件自己的小型持久存储 |
| `componentData(engine, { name, scope })` | `ComponentData` | 打开组件自己的私有数据目录 |
| `dictionary(name)` / `dictionary(engine, { namespace })` | `Dictionary` | 打开编译后的静态词典 |
| `userDictionary(name)` / `userDictionary(engine, { namespace })` | `UserDictionary` | 打开用于学习和查询的用户词典 |
| `projection(rules)` | `Projection` | 编译拼写变换规则 |
| `opencc(config)` | `Opencc` | 打开 OpenCC 文本转换器 |
| `schema(id)` | `Schema` 或 `null` | 将已部署的方案配置读成独立快照；以 `.` 开头的标识读取顶层配置 |
| `configFile(file)` | `ConfigFile` | 打开 YAML 配置文件；相对路径在 `<userDataDir>/` 下解析，`save()` 显式写回 |

墙上时钟毫秒使用 `Date.now()`，`rime` 不再包装。

`getInstallationId()` 每次调用都用 Rime 的配置解析器重新读取 `<userDataDir>/installation.yaml`，并返回其中的 `installation_id`。文件不存在、解析失败或没有非空值时返回 `null`；它不会返回 `"unknown"`，也不会自行生成 ID。不要把它当作稳定的硬件标识：用户可以改名，也可以把该文件复制到其他设备；部署或编辑后的新值在下一次调用即可见。

`userId` 与此不同，它是 deployer 的启动快照，在本次进程运行过 `installation_update` 任务之前可能一直是 `"unknown"`。组件需要当前安装标识时（例如选择统计分片）调用 `getInstallationId()`；在组件初始化时读取一次即可，不要在热循环中反复调用。部署前读到 `null` 时可以稍后重试。组件需要读取或显式保存其他 YAML 文件时使用 `configFile()`。

### `KeyInfo` 和修饰键

`KeyInfo` 是调用期间构造的普通对象：

```js
KeyInfo = {
  repr,                         // 例如 "F4"、"Shift+space"
  keycode, modifier,            // Rime 原始值；modifier 是位掩码
  shift, ctrl, alt, caps, super, release,   // 布尔值
}
```

`KeyModifier` 的位值：

| 标志 | 值 | 含义 |
| --- | --- | --- |
| `Shift` | `1` | Shift |
| `Lock` | `2` | Caps Lock，与 `key.caps` 同一位 |
| `Control` | `4` | Control |
| `Alt` | `8` | Alt |
| `Super` | `67108864` | Super，`1 << 26` |
| `Hyper` | `134217728` | Hyper，`1 << 27` |
| `Meta` | `268435456` | Meta，`1 << 28` |
| `Release` | `1073741824` | 按键释放，`1 << 30` |

对象被冻结，两种构建模式中的值一致。

`parseKey` 用于把配置中的按键与输入事件比较。Rime 负责按键名称，因此 `parseKey("`")` 和 `parseKey("grave")` 得到同一按键。精确比较使用 `keycode` 和 `modifier`：

```js
const wanted = parseKey(binding.accept);   // "Control+j"、"space"、"`"……
if (wanted && key.keycode === wanted.keycode &&
    key.modifier === wanted.modifier) { /* ... */ }
```

只检查某个修饰位时使用掩码：

```js
if ((key.modifier & KeyModifier.Control) !== 0) { /* Ctrl 已按下 */ }
```

`repr` 是 Rime 的规范写法，不一定与配置文本相同。例如反引号会变成 `grave`，所以不要只比较字符串。

`parseSequence` 读取 `send_sequence` 的语法：

```js
const keys = parseSequence("{Up}a{Control+j}");   // 三个 KeyInfo
for (const one of keys) engine.processKey(one.repr);
```

## 词典、学习与组件存储

### `Reverse`

`reverse(name)` 从方案数据目录打开反查词典，返回实时句柄：

| 方法 | 结果 |
| --- | --- |
| `lookup(text)` | Rime 为该文本保存的编码，或 `null` |
| `lookupStems(text)` | Rime 保存的词干，或 `null` |

`reverseFile(file)` 打开随方案分发的数据文件，例如 `lua/lunar.db` 或 `lua/data/charset.reverse.bin`。相对文件名先查用户数据目录，再查共享数据目录；绝对路径按原样使用。两个工厂在文件无法加载时都会抛错。

### `Dictionary`

`dictionary(name)` 从方案数据目录打开 `<name>.table.bin` 和 `<name>.prism.bin`。词典只读，并假定 prism 与词典同名。

`dictionary(engine, { namespace })` 按方案配置打开：

- `<namespace>/dictionary`
- `<namespace>/prism`，默认与词典相同
- `<namespace>/packs`

`namespace` 默认是 `"translator"`，所以 `dictionary(engine)` 打开方案翻译器的词典。方案使用不同 prism 名称或 packs 时应采用这种形式。

| 方法 | 结果 |
| --- | --- |
| `lookup(code, { predictive, limit })` | `{ text, comment, preedit, weight, spellings, commitCount }[]` |
| `decode(candidate)` | genuine 原生短语的音节数组副本，或 `null` |
| `candidate(spec)` | 不透明原生短语候选项输出 |

`lookup()` 返回副本。`spellings` 把词条编码解码成规范音节并返回新数组；`commitCount` 是保存的提交次数（静态词条为 `0`）。`weight` 是词典词条权重，不是候选项质量。不暴露 `remainingCodeLength` 等评分内部字段。

```js
export function create({ engine }) {
    const dict = dictionary(engine, { namespace: "translator" });
    for (const entry of dict.lookup("ni hao", { predictive: true, limit: 20 })) {
        // entry: { text, comment, preedit, weight, spellings, commitCount }
        console.log(entry.spellings);
    }
    return {
        *translate(input, segment) {
            const first = dict.lookup(input)[0];
            if (first) {
                yield dict.candidate({
                    text: first.text,
                    spellings: first.spellings,
                    comment: first.comment,
                    quality: first.weight,
                    start: segment.start,
                    end: segment.end,
                });
            }
        },
    };
}
```

### `UserDictionary`

`userDictionary(name)` 打开属于指定词典的用户词典。名称带变体后缀时，例如 `luna_pinyin.simp`，使用点号前的语言部分，与 `translator/dictionary` 的处理一致。

`userDictionary(engine, { namespace })` 读取命名空间下的配置：

- `enable_user_dict`，默认 `true`。
- `user_dict`，默认为 `dictionary` 的语言部分。
- `db_class`，默认 `userdb`。
- `namespace` 默认为 `"translator"`。

方案禁用用户词典时，打开句柄会抛错。学习对组件是可选功能时，应捕获这个错误。

句柄绑定到打开它的组件，应在 `create()` 中打开，再从处理函数使用。`learn()` 和 `forget()` 的写入会立即进入用户数据库，不参与当前组合的原生学习事务。同一词典的另一个句柄可以看到写入，下一次进程运行也能看到。需要让 Rime 学习组件自己生成的候选项时，用 `candidate()` 构造并输出，见[可学习候选项](#可学习候选项)。

| 方法 | 结果 |
| --- | --- |
| `lookup(code, { predictive, limit })` | `{ text, comment, preedit, customCode, weight, spellings, commitCount }[]` |
| `learn(entry, commits = 1)` | boolean；`entry` 为 `{ text, customCode }` |
| `forget(entry)` | boolean；从该项移除一次上屏计数 |
| `candidate(spec)` | 不透明候选项输出，由 Rime 原生内存学习 |
| `reload()` | boolean；外部同步后重建内存缓存 |

`customCode` 是 Rime 应保存的编码，通常用空格分隔音节。它必填，宿主不会从文本猜测。`lookup()` 还返回 `spellings`（`customCode` 按空白拆出的音节）和 `commitCount`。

`candidate(spec)` 接受必填的 `text` 和非空 `customCode`，以及可选的 `comment`、`preedit`、`type`、`quality`、`weight`、`commitCount`、`start`、`end`；字段无效时抛错。它本身不写数据库：应把不透明且冻结的结果从翻译器或过滤器输出，让 Rime 原生内存在上屏或删除候选项时学习或移除它。

用户数据库拒绝更新时，例如只读，`learn()` 和 `forget()` 返回 `false`。词典无法加载时，打开句柄会抛错。名称形式使用默认 `userdb` 类，命名空间形式遵循 `db_class`。

### `Projection`

`projection(rules)` 编译方案中 `spelling_algebra` 列表使用的规则。`apply(text)` 返回转换后的文本；没有规则匹配时返回 `null`。

```js
const p = projection(["xlit/ABCD/abcd/"]);
p.apply("ABC");   // "abc"
p.apply("123");   // null
```

### `Opencc`

`opencc(config)` 打开 OpenCC 1.0 JSON 配置，查找顺序与 Rime 的 simplifier 相同：相对文件名先查 `<userDataDir>/opencc/`，再查 `<sharedDataDir>/opencc/`；绝对路径按原样使用。旧的 `.ini` 配置和缺失文件会抛错。文件存在但配置损坏时，librime 会记录日志，转换器退化为空操作：文本原样返回，整词转换没有结果。

句柄绑定到打开它的组件，应在 `create()` 中打开并复用。

| 方法 | 结果 |
| --- | --- |
| `convertText(text)` | 转换后的文本；没有变化时返回 `text` |
| `convertWord(text)` | 整个词的词典转换结果；没有匹配时返回 `null` |
| `randomConvertText(text)` | 随机变体；没有变化时返回 `text` |

```js
const converter = opencc("t2s.json");
converter.convertText("電話號碼");   // "电话号码"
converter.convertWord("裡");         // ["里"]
```

### `Store`

`store(name)` 在用户数据目录下打开小型 JSON 键值存储，保存组件自己的状态，不承担 Rime 学习功能。

值必须能由 `JSON.stringify` 表示。函数、循环引用等值在 `set()` 时抛错。`get()` 和 `entries()` 每次返回新副本，修改副本不会写回存储。

写入立即生效，下一进程也能读取。静态方案数据应使用 `dictionary()` 或 `reverse()`，学习词条使用 `userDictionary()`。

存储会把所有值保存在内存，并在每次修改时重写一个 JSON 文件，不适合词典规模的数据。同一进程中，同名存储由所有句柄共享，因此处理器和过滤器可以通过它共享同一份记录。

句柄绑定到打开它的组件，应在 `create()` 中创建。回调内打开的句柄只在当前调用有效。`name` 是普通文件名，不是路径。

| 方法 | 结果 |
| --- | --- |
| `get(key)` | 解析后的值，或 `undefined` |
| `set(key, value)` | 写入 JSON 值 |
| `delete(key)` | boolean；键存在时为 `true` |
| `keys()` | 只包含键的列表 |
| `entries()` | 无原型的普通对象，包含解析后的值 |
| `clear()` | 删除所有条目 |

### `ComponentData`

`componentData(engine, { name, scope })` 打开组件自己的私有目录，用于保存组件文件。它不是 Rime 的用户词典，不会写入 `.userdb` 数据库，也不参与 Rime 的用户词典同步。适合保存 `store()` 不适合承载的较大或按文件组织的数据，例如紧凑表、计数分片或固定词导出文件。学习词条仍属于 `userDictionary()`，静态方案数据仍应放在方案词典或反查文件中。存储方式的选择、用 `std`/`os` 原子替换、二进制缓存和保留格式的 YAML 修改，见[文件、静态数据与缓存](files.zh-CN.md)。

`scope` 默认为 `"schema"`，对应两种位置：

| 作用域 | 目录 |
| --- | --- |
| `"schema"` | `<userDataDir>/js-data/schema/<schemaId>/<name>/` |
| `"user"` | `<userDataDir>/js-data/user/<name>/` |

`name` 是普通目录名，不是路径；应选择对使用它的组件或子系统唯一的名称，例如 `example.fixed` 或 `example.stats`。句柄绑定到打开它的组件：在 `create()` 中打开并复用该句柄。回调内打开的句柄只在当前调用期间有效。

所有文件名都是该目录内的相对路径。绝对路径、`..`、反斜杠、NUL、盘符冒号以及保留的 `.tmp` 目录都会被拒绝。写入时会自动创建父目录。接口中的路径使用 `/`；`list()` 返回排序后的 `/` 分隔相对路径，并可按相对路径前缀过滤（`"dir/"` 只列出该目录下的文件）。

| 方法 | 结果 |
| --- | --- |
| `list(prefix?)` | 排序后的普通文件相对路径，可按前缀过滤 |
| `exists(name)` | boolean；普通文件存在时为 `true` |
| `readText(name)` | UTF-8 文本；文件不存在时为 `null`，UTF-8 无效时抛错 |
| `writeText(name, text)` | 以原子替换方式写入 UTF-8 文本 |
| `readBytes(name)` | 新的 `Uint8Array` 副本；不存在时为 `null` |
| `writeBytes(name, bytes)` | 以原子替换方式写入 `Uint8Array` 或 `ArrayBuffer` |
| `remove(name)` | boolean；文件原先存在时为 `true` |

读取不存在的文件返回 `null`；目标是目录或其他非文件条目时抛错。写入是原子的：临时文件先放在私有 `.tmp` 目录，再重命名覆盖目标，因此写入失败不会破坏旧文件。`list()` 不显示 `.tmp`。接口不提供跨文件事务或文件锁；并发写入的组件应通过组件状态协调，或写入不同文件。失败或中断的写入不会损坏已有文件，但可能在 `.tmp` 中留下未被引用的文件。

## 日志

`console` 写入 Rime 日志，不写 stdout，因此在守护进程和终端中行为一致。

| 方法 | 日志级别 |
| --- | --- |
| `console.debug`、`console.info`、`console.log` | INFO |
| `console.warn` | WARNING |
| `console.error` | ERROR |

参数用空格连接。字符串原样显示，其他值按 JSON 显示，例如 `{ a: 1 }` 输出 `{"a":1}`。

- 循环引用或 `toJSON` 抛错等无法 JSON 表示的值，回退到对象自己的字符串形式；普通对象通常是 `[object Object]`。
- 连字符串形式也没有的值，例如 `Symbol`，显示 `<unprintable value>`。
- `Error` 输出消息和堆栈。
- 每行带组件名：

```text
js: 'date_translator': unexpected input "2000-13-01"
```

控制台方法总是同步执行，每次调用写一条日志，并返回 `undefined`。无法格式化某个值也不会破坏组件。不要在遍历候选项的循环里逐项输出日志。

导入 `std` 后也可以使用 `std.printf`，但它写 stdout，守护进程通常会丢弃。组件日志应使用 `console`。

## 错误回退

处理函数抛错不会破坏引擎。宿主记录消息和脚本堆栈，再按入口处理：

| 组件或处理函数 | 回退行为 |
| --- | --- |
| 翻译器，首次输出前抛错 | 没有候选项，继续下一个翻译器 |
| 翻译器，已经输出后抛错 | 保留已交付候选项，停止后续产出 |
| 过滤器 | 原样传递上游，包括已经读取的部分 |
| 处理器 | `"noop"` |
| 分段器 | 保持分段不变并继续 |
| `tagsMatch` | `false`，不应用过滤器 |

候选项既不是字符串也不是对象，或普通对象缺少 `text` 时，本轮翻译的剩余部分会终止。展开候选视图得到的对象正属于后一种情况，错误信息会指出这个问题。

## 状态、生命周期和资源清理

每个进程只有一个 JavaScript 运行时，由所有引擎和会话共享。

- 模块顶层状态是进程级状态，跨方案和会话共享。
- 组件私有状态放在 `create()` 闭包。
- 同一引擎的组件通过 `engine.shared` 共享状态，最后一个组件销毁时释放。
- 组件随创建它的引擎存活，在引擎重载或关闭时销毁。

`engine`、`engine.context`、`engine.schema`、`engine.schema.config`、词典句柄以及组件数据句柄都有有效期。组件存活期间可以使用，组件销毁后继续使用会抛错：

```text
"<name> is no longer live; it belonged to a component that has been destroyed"
```

候选和分段视图的有效期更短，只覆盖产生它们的调用。

宿主串行化 JavaScript 调用，并在每次进入时刷新引擎栈限制。脚本可以回调引擎，例如调用 `context.commit()`，不会因此破坏调用状态。

### `dispose()`

组件销毁时调用一次，触发场景包括引擎重载、方案切换和插件关闭。它必须幂等，也不应抛错。抛出的错误会记录并吞掉，让清理流程继续。此后宿主不会再调用该组件。

两种写法都可以：

```js
export function create() {
  return {
    translate() { /* ... */ },
    dispose() { /* ... */ },
    [Symbol.dispose]() { /* ... */ },
  };
}
```

同时定义时只调用 `dispose()` 一次。宿主只调用这一个同步清理方法；需要更早释放资源时，在脚本中使用 `using` 或 `try`/`finally`。

宿主不调用 `[Symbol.asyncDispose]`，也不等待异步清理。异步清理只有第一个 `await` 之前的部分会执行。

## 可选的资源限制

两个环境变量限制脚本单次调用时间和运行时堆，默认都关闭：

| 环境变量 | 作用 |
| --- | --- |
| `RIME_JS_TIMEOUT_MS` | 超过指定毫秒数后中止一次 JavaScript 调用 |
| `RIME_JS_MEMORY_MB` | 限制运行时堆大小 |

两者只在运行时创建时读取一次，只接受正整数。负数、单位后缀等其他值会记录 WARNING 并忽略，对应限制保持关闭。
