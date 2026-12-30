# 不构建 librime 的组件测试

[English](testing.md) | 简体中文

组件的处理函数是普通 JavaScript。`test/js/` 中的测试宿主用 JavaScript 实现文档约定的 `rime` 模块，可以在没有词典、输入法和 librime 构建的情况下运行组件。

```js
import test from "node:test";
import assert from "node:assert/strict";

import { createHost } from "./test/js/harness.js";
import * as sample from "./sample/js/date_translator.js";

test("date_translator answers its own input", () => {
    const host = createHost();
    const translator = host.translator(sample, { name: "date_translator" });
    const candidates = translator.query("date");
    assert.equal(candidates.length, 2);
});
```

`npm test` 会运行宿主自身测试和全部示例测试，要求 Node `22.15` 或更新版本，以使用 `module.registerHooks`。测试没有第三方依赖。

Node `22.14` 及更早版本会回退到异步 `module.register`，同一条命令仍可运行，但会打印弃用警告。

## 加载被测组件

`test/js/rime.js` 是测试用的 `rime` 模块。`loader.js` 负责映射模块名，`register.js` 把映射安装到当前 Node 进程：

```bash
node --import ./test/js/register.js --test path/to/tests
```

加载器也处理 `./utils/date.js` 这类相对导入，解析方式与 librime 中一致。

测试检出目录之外的组件时，按文件路径导入组件，并让 Node 加载本仓库的 `register.js`。测试文件可以放在组件旁边，也可以放进 `test/js/`。`"rime"` 始终来自测试宿主，不是 `node_modules` 中的包。

Bun 和 Deno 也能加载宿主，但分别需要配置 `tsconfig.json` 的 `paths` 或 import map。仓库测试使用 `node:test`，所以 `npm test` 只支持 Node。

## 构造测试环境

`createHost()` 创建一个带单方案的模拟引擎。可传入 `schemas`、`schemaId`，或用 `config` 简写配置：

```js
const host = createHost({
    config: { partial_commit: { control_digits: true } },
});
```

四类加载器都会用 `engine`、`name`、`namespace`、`kind` 调用模块的 `create()`，并返回处理对象和驱动器：

| 加载器 | 驱动器 | 返回值 |
| --- | --- | --- |
| `host.translator(module, info)` | `query(input, segment?, limit?)` | `Candidate[]` |
| `host.filter(module, info)` | `apply(translation, segment?)` | `Candidate[]` |
| `host.processor(module, info)` | `process(reprOrKey)` | `"accepted"`、`"rejected"` 或 `"noop"` |
| `host.segmentor(module, info)` | `segment()` | 处理函数的结果 |

`info` 默认以组件类型作为名称。组件读取模块标识或配置命名空间时，应传入 `{ name, namespace }`。

用 `host.compose()` 设置输入组合。测试中的候选数据可以带 `syllables` 模拟 `Phrase` 的音节边界，带 `kind`/`phrase` 模拟原生类别和短语元数据，也可以带 `queryRange` 模拟原生查询来源。`syllables` 与 `kind`/`phrase` 是测试宿主扩展，不属于组件构造普通候选项的正式接口：

```js
host.compose({
    input: "nihaoa",
    segments: [
        { start: 0, end: 2, status: "selected", candidates: [{ text: "你" }] },
        {
            start: 2,
            end: 6,
            status: "guess",
            candidates: [{ text: "好嘛", syllables: [{ start: 2, end: 4 }, { start: 4, end: 6 }] }],
        },
    ],
});
```

上屏文本按引擎发出顺序记录在 `host.committed`。`host.update()` 触发更新通知，让监听 `update` 的组件看到 `compose()` 设置的组合。`component.dispose()` 调用组件的 `dispose()`，并取消组件通过 `context.on()` 创建的全部订阅，包括处理函数运行期间创建的订阅。

`reverse()` 读取测试宿主注册的表：

```js
const host = createHost({
    config: { translator: { dictionary: "wanxiang_pro" } },
    reverse: { wanxiang_pro: { "你": "ni", "好": "hao" } },
});
```

值应与插件反查结果一致。例如词典中保存 `ni;NI` 时，两部分都要保留。测试宿主尚未实现 `reverseFile()`。

## 宿主模拟的行为

- `Candidate` 是只读视图，包括 `with()`、`genuine`、`syllables`、`kind`、`phrase` 和 `queryRange`。
- `Composition` 对象本身只读。
- `Segment` 是可写视图。`addTag()`、`removeTag()`、`setStatus()`、`setPrompt()` 会修改当前分段；`tags` 属性返回的数组本身只读。
- `Context` 包括输入、光标、已确认位置、分段、上屏历史、选项、属性、读取辅助函数、组合操作和事件。操作会触发相应通知；入口权限、原生索引截断、事件回调作用域和错误隔离都与运行时契约一致。
- `Config` 支持 `/` 分隔路径、`@N` 列表项、读取时的标量转换和类型化读写；另有 `Schema`、`Engine`、`engine.shared`。
- `store` 使用相同的 JSON 值规则、文件封装和原子写入。
- `componentData` 使用相同的目录布局、符号链接与路径检查、UTF-8 检查和按文件原子写入。
- 处理函数失败时采用文档规定的回退行为并通过 `console.error` 记录；在 `create()`、处理函数或事件回调中创建的订阅会由 `dispose()` 释放。
- `reverse()` 查询注册表。
- `harness.key("Control+d")` 使用 Rime 的 X11 keysym 和修饰键掩码构造 `KeyInfo`，让处理器看到对应的 `repr`、`keycode` 和标志。
- 翻译器、过滤器和分段器采用与插件相同的默认值；字符串会转成带组件类型和分段范围的候选项。

候选视图及其原型都被冻结，字段不在对象自身，因此 `{ ...candidate }` 得到 `{}`。测试中也应输出普通候选数据，或使用 `with()`。

`Composition.hasFinishedComposition()` 采用插件自己的判断规则：最后一个非空分段已选。这也是组件在 Windows 上看到的行为，而不是调用未导出的 `Composition` 方法。

## 不能在这里测试的行为

下列接口会抛出带有功能名称的 `UnsupportedError`，不会返回看似合理的结果：

- `dictionary()`、`userDictionary()`、`reverseFile()`、`projection()`、`opencc()`、`schema()`、`configFile()`。
- `parseKey()`、`parseSequence()`。
- `engine.processKey()`、`engine.processor()`、`engine.translator()`。
- `context.clearPreviousSegment()`、`reopenPreviousSegment()`、`reopenPreviousSelection()`。

测试宿主也不会：

- 运行完整处理器链。
- 从翻译器构建菜单。
- 执行 Rime 的引擎策略。
- 在输入末尾选择候选项后自动上屏；`context.select()` 只把分段标记为已选。
- 在 `context.on()` 的两个阶段之间执行 Rime 的处理逻辑。宿主会接受并校验 `{ order }`，也会先运行 `before` 回调、再运行 `after` 回调，但两阶段之间没有引擎行为。
- 实际重新计算组合；`refreshNonConfirmedComposition()` 只检查权限，不执行操作。
- 在 `dispose()` 后使句柄和视图失效；租约错误与调用作用域视图生命周期的测试应放进驱动真实引擎的 C++ 测试。
- 解析完整 YAML；`getInstallationId()` 只读取 Rime 写出的简单顶层标量。

依赖这些交互的测试应放进驱动真实引擎的 C++ 测试。

`Context._reset`、`_enter`、其他下划线开头的成员以及 `__host` 导出都是测试设施。它们在 librime 中不存在，组件不能调用。

测试宿主与 librime 行为不一致时，以 librime 为准。应修正宿主，并添加宿主测试，防止差异再次出现。发布前还要运行 [契约测试](contract-tests.zh-CN.md)，并至少在真实 librime 中验证一次组件。
