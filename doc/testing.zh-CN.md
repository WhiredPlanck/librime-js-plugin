# 不构建 librime 的组件测试

[English](testing.md) | 简体中文

组件处理函数就是普通 JavaScript。`test/js/` 里的测试宿主用 JavaScript 实现了文档约定的 `rime` 模块，因此不构建 librime、不准备词典、不启动输入法，也能在 Node 中运行组件。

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

`npm test` 会运行宿主测试和全部示例测试。它需要 Node `22.15` 或更新版本，因为用到了 `module.registerHooks`；测试没有第三方依赖。

Node `22.14` 及更早版本会回退到异步的 `module.register`。同一条命令仍能运行，只是会打印弃用警告。

## 加载被测组件

`test/js/rime.js` 是测试宿主对 `rime` 模块的实现。`loader.js` 把模块名映射过去，`register.js` 把映射安装到当前 Node 进程：

```bash
node --import ./test/js/register.js --test path/to/tests
```

加载器也解析 `./utils/date.js` 这类相对导入，规则与 librime 中一致。

要测试本仓库之外的组件，按路径导入模块，并让 Node 加载本仓库的 `register.js`。测试文件可以放在组件旁边，也可以放在 `test/js/` 中。`"rime"` 始终来自测试宿主，不来自 `node_modules`。

Bun 和 Deno 也能加载这个宿主，分别需要配置 `tsconfig.json` 的 `paths` 或 import map。仓库测试依赖 `node:test`，所以 `npm test` 只支持 Node。

## 构造测试环境

`createHost()` 创建一个带单个方案的模拟引擎。可以传入 `schemas`、`schemaId`，也可以用 `config` 简写配置：

```js
const host = createHost({
    config: { partial_commit: { control_digits: true } },
});
```

四类加载器都会用 `engine`、`name`、`namespace`、`kind` 调用模块的 `create()`，然后返回处理对象和驱动器：

| 加载器 | 驱动器 | 返回值 |
| --- | --- | --- |
| `host.translator(module, info)` | `query(input, segment?, limit?)` | `Candidate[]` |
| `host.filter(module, info)` | `apply(translation, segment?)` | `Candidate[]` |
| `host.processor(module, info)` | `process(reprOrKey)` | `"accepted"`、`"rejected"` 或 `"noop"` |
| `host.segmentor(module, info)` | `segment()` | 处理函数的结果 |

`info` 默认用组件类型作为名称。组件会读取模块标识或配置命名空间时，应传入 `{ name, namespace }`。

用 `host.compose()` 设置组合状态。测试候选数据可以带 `syllables` 模拟 `Phrase` 的音节边界，带 `kind`/`phrase` 模拟原生类别和短语元数据，也可以带 `queryRange` 模拟原生查询来源。`syllables`、`kind`、`phrase` 和 `queryRange` 都是测试宿主扩展，不属于普通候选项数据的正式接口；其中 `queryRange` 只用于模拟原生查询产生的视图来源：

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

上屏文本按引擎发出的顺序记录在 `host.committed`。`host.update()` 会触发更新通知，监听 `update` 的组件因此能看到 `compose()` 设置的组合。`component.dispose()` 调用组件的 `dispose()`，并取消组件通过 `context.on()` 创建的所有订阅，包括在处理函数运行期间创建的订阅。

`reverse()` 读取测试宿主注册的反查表：

```js
const host = createHost({
    config: { translator: { dictionary: "example_dict" } },
    reverse: { example_dict: { "你": "ni", "好": "hao" } },
});
```

返回值应与插件反查结果一致。例如词典中存的是 `ni;NI`，两部分都要保留。测试宿主尚未实现 `reverseFile()`。

## 宿主模拟了哪些行为

- `Candidate` 是只读视图，提供 `with()`、`genuine`、`syllables`、`kind`、`phrase` 和 `queryRange`。
- `Composition` 对象本身只读。
- `Segment` 是可写视图。`addTag()`、`removeTag()`、`setStatus()`、`setPrompt()` 会修改当前分段；`tags` 返回的数组本身只读。
- `Context` 包含输入、光标、已确认位置、分段、上屏历史、选项、属性、读取方法、组合操作和事件。操作会触发相应通知；入口权限、原生索引截断、事件回调作用域和错误隔离与运行时契约一致。
- `Config` 支持 `/` 分隔路径、`@N` 列表项、读取标量时的类型转换和类型化读写；此外还有 `Schema`、`Engine`、`engine.shared`。
- `store` 使用相同的 JSON 值规则、文件封装和原子写入。
- `componentData` 使用相同的目录布局、符号链接和路径检查、UTF-8 检查以及按文件原子写入。
- 处理函数失败时会按文档规定的行为回退，并通过 `console.error` 记录日志；在 `create()`、处理函数或事件回调中创建的订阅由 `dispose()` 释放。
- `reverse()` 查询注册表。
- `harness.key("Control+d")` 用 Rime 的 X11 keysym 和修饰键掩码构造 `KeyInfo`，处理器收到的 `repr`、`keycode` 和标志与真实环境一致。
- 翻译器、过滤器和分段器沿用插件默认值；字符串会转成带组件类型和分段范围的候选项。

候选项视图及其原型都已冻结，字段不在对象自身上，所以 `{ ...candidate }` 得到 `{}`。测试里应输出普通候选数据，或者改用 `with()`。

`Composition.hasFinishedComposition()` 按插件自己的规则判断：最后一个非空分段已选中。这也是组件在 Windows 上看到的行为，不会调用未导出的 `Composition` 方法。

## 测试宿主缺少的行为

下列接口会抛出带功能名称的 `UnsupportedError`，不会返回看似合理的结果：

- `dictionary()`、`userDictionary()`、`reverseFile()`、`projection()`、`opencc()`、`schema()`、`configFile()`。
- `parseKey()`、`parseSequence()`。
- `engine.processKey()`、`engine.processor()`、`engine.translator()`。
- `context.clearPreviousSegment()`、`reopenPreviousSegment()`、`reopenPreviousSelection()`。

测试宿主也不会：

- 运行完整处理器链。
- 从翻译器构建菜单。
- 执行 Rime 的引擎策略。
- 在输入末尾选中候选项后自动上屏；`context.select()` 只把分段标记为已选中。
- 在 `context.on()` 的两个阶段之间执行 Rime 的处理逻辑。宿主会接受并校验 `{ order }`，也会先运行 `before` 回调再运行 `after` 回调，但两阶段之间没有引擎行为。
- 实际重算组合；`refreshNonConfirmedComposition()` 只检查权限，不执行操作。
- 在 `dispose()` 后让句柄和视图失效。租约错误和调用作用域视图生命周期的测试应放到驱动真实引擎的 C++ 测试里。
- 解析完整 YAML；`getInstallationId()` 只读取 Rime 写出的简单顶层标量。

依赖这些交互的测试应放进驱动真实引擎的 C++ 测试。

`Context._reset`、`_enter`、其他下划线开头的成员以及 `__host` 导出都是测试宿主内部的实现。它们在 librime 中不存在，组件不能调用。

测试宿主和 librime 行为不一致时，以 librime 为准。应修正宿主并增加宿主测试，避免同样的差异再次出现。发布前还要运行 [契约测试](contract-tests.zh-CN.md)，并至少在真实 librime 中运行一次组件。
