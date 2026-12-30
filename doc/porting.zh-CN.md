# 移植现有组件

[English](porting.md) | 简体中文

移植应依据组件行为，而不是原代码的文件结构。接口约定见 [JavaScript 组件 API](js-api.zh-CN.md)，可用写法可参考 [`sample/`](../sample/README.zh-CN.md)。

## 工作流程

1. 写下组件读取什么、怎样决定、输出什么、跨轮次保留什么，以及失败时怎样处理。
2. 把每项需求对应到 API。如果看起来需要原始数据库、`eval`、词典条目或异步处理函数，先看 [设计说明](design.zh-CN.md)，不要直接做变通实现。
3. 写满足行为的最小 JavaScript，用 [Node 测试宿主](testing.zh-CN.md) 测试，并把用例加入 `test/js/samples.test.js`。
4. 只有行为依赖真实词典、部署或按键路由时，再增加 C++ 测试。
5. 记录与原始组件的有意差异，并更新示例文档。

先判断组件类型。**产品功能**在宿主完整时仍然需要，因此可以作为新增 API 的依据。**宿主限制变通**只是因为宿主缺少能力而存在；应修宿主或记录限制，不要把变通方式固化成契约。**打包或日志**脚本不需要组件 API。

API v2 的设计来自对真实方案中 Lua/qjs 组件的移植。特定方案的完整移植及其数据不属于本仓库；这里每种能力只保留一个代表性示例。

## Lua 和 qjs 写法转换

| 原始写法 | 当前接口 |
| --- | --- |
| `constructor(env)` / `finalizer()` | `create({...})` / `dispose()` |
| `new Candidate(...)` 或直接修改候选项 | 普通候选数据、`candidate.with({...})`；生成原生短语用 `dictionary().candidate(spec)`，需要学习时用 `userDictionary().candidate(spec)` |
| 生成器用 `return iter` 交回上游 | 改为 `yield* iter` |
| Lua 前导 `*`、`*T`/`*F`/`*P` 后缀 | 删除；组件类型由声明决定 |
| Lua 点号 `require` | ES module 相对导入 |
| 以 `*module*export` 让一个文件承担多个角色 | 每个组件实例对应一个模块；在 `create()` 中按 `kind` 和 `namespace` 分支（见 `sample/js/user_pin.js`），或使用 `rime.js` 的具名导出 |
| 直接写 `segment.selected_index` | `context.highlight(index)`；索引会裁剪，发出 `update` 而不是 `select`，不改变分段状态 |
| npm 依赖 | 先 vendor 或 bundle；加载器不解析裸 `node_modules` |

需要保留候选项的学习身份时，原样输出上游视图，或使用 `candidate.with(...)`。不要重建一个字段相同的新对象。一个模块也可以承担多个角色或多个实例：`create({ kind, namespace })` 同时拿到两者，示例按 `kind` 分支，再从 `namespace` 下读取配置。方案还可以用 `module@alias` 多次注册同一个模块。

## 能力对应

| 移植任务 | 接口 |
| --- | --- |
| 读取输入、光标、preedit、已选候选项或已上屏文本 | `context` 的读取接口、`getPreedit()`、`getCandidatePreview()`、`commitHistory` |
| 遍历分段或查看组合状态 | `context.segment`、`context.segments`、`context.composition` |
| 改写候选项文本、注释、preedit 或范围 | `candidate.with({ text, comment, preedit, start, end })` |
| 预读并重排或隐藏候选项 | 过滤器接收的可迭代对象 |
| 读取方案配置，包括嵌套路径 | `config.get(path)` 和类型化读取方法 |
| 读取另一个方案或顶层配置 | `schema(id)` 返回独立的 `Schema` 快照或 `null`；以 `.` 开头的标识读取 `".default"` 等顶层文件 |
| 读取、修改并显式保存 YAML 配置文件 | `configFile(file)`，使用 `Config` 方法及 `ConfigFile.save()` |
| 保存组件内或同引擎共享状态 | `create()` 闭包、`engine.shared` |
| 持久化少量记录 | `store`，或自行用 `std` 管理文件 |
| 静态词典、反查、用户词典 | `dictionary()`、`reverse()`、`reverseFile()`、`userDictionary()` |
| OpenCC 文本转换 | `opencc()` 及 `convertText()`、`convertWord()`、`randomConvertText()` |
| 构造由 Rime 学习的候选项 | `userDictionary().candidate(spec)` |
| 用词典音节构造原生短语 | `dictionary().candidate({ spellings, ... })` |
| 解析按键绑定 | `parseKey()`、`parseSequence()` |
| 订阅事件、切换方案或注入按键 | `context.on()`、`engine.applySchema()`、`engine.processKey()` |
| 包装内置组件 | `engine.processor(name, { namespace })`、`engine.translator(name, { namespace })` |
| 读取音节边界 | `candidate.syllables`、`composition.syllables` |
| 读取原生候选项的查询区间 | `candidate.queryRange` |
| 读取候选项原生类别或短语元数据 | `candidate.kind`、`candidate.phrase` |
| 解码原生短语的词典音节 | `dictionary().decode(candidate)` |
| 读取或构造原始词典条目 | `dictionary().lookup()` 返回带 `spellings`、`commitCount` 的词条副本；短语用 `dictionary().candidate({ spellings, customCode, ... })` 构造 |

## 常见移植方式

- **只改呈现行为。** 使用 `candidate.with({ text, comment, preedit, start, end })`。过滤器改写文本或扩展候选项范围时仍保留原词典候选项身份，学习仍使用 `genuine`。
- **读取原生候选项元数据。** 用 `candidate.kind` 读取具体原生类别，用 `candidate.phrase` 读取 genuine 原生短语的语言、词条权重和提交次数；两者只读，过滤器 shadow 的 `phrase` 为 `null`，`genuine.phrase` 保留数据。用 `dictionary().decode(candidate)` 以新数组取得 genuine 短语的音节，不读取原始 `DictEntry` 或 `Code`。
- **构造原生短语。** `dictionary().candidate({ text, spellings, customCode, ... })` 构造绑定到词典语言（按 Rime `Memory` 规则解析）的 `Phrase`；`spellings` 编码进词典 code，`customCode` 原样保存。`weight` 是词条权重，与候选项 `quality` 独立；`commitCount` 对应 `DictEntry::commit_count`。需要方案用户词典学习生成的词时使用 `userDictionary().candidate(spec)`。
- **用 OpenCC 转换文本。** 在 `create()` 中用 `opencc("t2s.json")`（或其他 OpenCC 1.0 JSON 配置）打开一次并复用句柄。相对名称先查用户目录、再查共享目录下的 `opencc/`；绝对路径按原样使用，`.ini` 或缺失文件会抛错。没有转换时 `convertText()` 返回原文本；没有词典匹配时 `convertWord()` 返回 `null`。转换器可选时捕获打开错误，Lua 移植中缺少配置时通常也这样做。
- **读取另一个方案或保存 YAML 文件。** 用 `schema(id)` 获取已部署方案配置的独立快照；`schema(".default")` 读取 `default.yaml` 等顶层文件。方案不可用时返回 `null`，并且不影响引擎。组件自己的 YAML 文件使用 `configFile(file)`，修改后显式调用 `save()` 以原子替换写回。相对路径只在 `<userDataDir>/` 下解析，绝对路径按原样使用；文件不存在时从空配置开始，已有文件是非法 YAML 时抛错。其他写入者修改文件后应重新打开；`installation.yaml` 的只读读取继续使用 `getInstallationId()`。
- **重排或隐藏。** 惰性读取上游，只保留需要的预读窗口，再按目标顺序输出。不输出任何候选项即可隐藏。组件私有状态放在 `create()` 闭包。
- **包装内置引擎组件。** 使用 `engine.processor(name, { namespace })` 或 `engine.translator(name, { namespace })`。返回的是直接调用的句柄，不会自动注册进组件链。
- **处理按键和编辑组合。** 处理器可以使用输入编辑方法和 `setInput()`、`setCaretPos()` 等仅处理器可用操作。回注的按键会再次经过处理器链，组件要忽略自己注入的按键。
- **读取按键绑定。** `accept` 用 `parseKey()`，`send_sequence` 用 `parseSequence()`；比较 keycode 和 modifier，不要比较 `repr` 文本。
- **让 Rime 学会组件自己生成的词条。** 用 `userDictionary(engine, { namespace }).candidate({ text, customCode, ... })` 构造，并从翻译器或过滤器输出；原生内存在上屏时学习它，删除候选项时移除。过滤器可用 `candidate.with()` 修改呈现，不丢失学习身份。
- **持久化组件数据。** 小型 JSON 状态使用 `store(name)`。静态表作为方案的词典或反查文件；学习内容使用 `userDictionary()`。如果原组件只是用 `LevelDb` 保存自己的记录（例如按编码保存的固定词列表），小型数据可用 `store()`，较大或按文件组织的数据可用 `componentData(engine, { name, scope })`；它不能用来访问 Rime 的用户词典数据库，也不需要模仿 `.userdb` 的同步格式。`sample/js/user_pin.js` 把固定词列表保存为一条 `store()` 记录，由它的处理器、过滤器和翻译器共享。记录应保持较小，因为每次修改都会重写整个文件。`sample/js/sharded_pins.js` 演示通过 `engine.shared` 共享缓存的方案级哈希分片，`sample/js/input_stats.js` 演示按日分片并跨安装汇总的用户级数据。当前安装名使用 `getInstallationId()` 读取，不要在 JavaScript 中自行解析 `installation.yaml`，也不要使用 `userId`；它每次调用重新读取文件，没有可用 ID 时返回 `null`。
- **读取已选候选项的身份。** `context.segment.selectedCandidate` 和 `getCandidateAt(index)` 返回带 `genuine`、`with()` 的实时候选视图；`context.getSelectedCandidate()` 只返回普通副本。移植需要学习身份或改写原候选项时，应使用视图。在事件回调中，除非回调必须早于 Rime 推进组合，否则应重新读取实时视图；`select` 钩子默认在 Rime 的处理器之后运行，需要前置处理时使用 `{ order: "before" }`。
- **改写后移动菜单选择。** 调用 `refreshNonConfirmedComposition()`，再调用 `context.highlight(index)`。索引未变化时 `highlight()` 返回 `false`，发出的是 `update` 而不是 `select`；它不等同于直接给旧的 `selected_index` 赋值。
- **流式读取原生翻译器。** `engine.translator(name, { namespace })` 提供惰性迭代 `iterate(input, segment?, limit?)`，以及返回已生成快照的 `query(input, segment?, limit?)`（默认最多 1,000 项）。Lua 翻译器循环如果提前退出或只预读少量候选项，应移植到 `iterate()`：它每次 `next()` 只拉取一个候选项，循环跳出或调用 `return()` 时立即关闭原生翻译对象，省略 `limit` 时一直运行到耗尽。结果很小或脚本本来就需要全部候选项时使用 `query()`。见 `doc/benchmark.zh-CN.md` 中的基准用例。
- **分开处理代理查询坐标。** 移植代码用变换后或更长的代理输入调用原生翻译器时，`candidate.start`、`candidate.end` 仍是 `context.input` 索引，供 Rime 安排位置。用 `candidate.queryRange` 配合查询字符串读取消耗的编码或填充字符，并在输出 `candidate.with({ quality })` 前自行计算质量补偿；原生质量统计的是代理输入，不会自动修正。`with()` 会保留 `queryRange`。
- **不用 `eval` 求值计算器输入。** 插件没有字符串求值 API；用有界白名单解释器解析表达式。`sample/js/calculator_translator.js` 使用 `sample/js/utils/expression.js` 提供的安全 JavaScript 表达式子集；支持的语言、限制和安全规则见[安全的 JavaScript 表达式](expression.zh-CN.md)，其他语法可以引入自己的解析器。
- **明确保留学习行为。** JavaScript 直接生成的普通候选项不会被 Rime 学习。需要 Rime 学习组件自己生成的词，并支持原生删除和撤销时，使用 `userDictionary().candidate(spec)`；需要禁止某个已有候选项被学习时，从菜单中隐藏它，而不是尝试取消单个词条的学习。原生学习还要求方案中存在记忆组件，并且仍遵守 `private_mode`。
- **让已生成的句子可重新编辑。** 上屏前把分段状态改回 `selected`。`reopenPreviousSegment()` 只重新打开末尾待处理分段，不是撤销确认。
- **在分段内部截取部分上屏。** 使用 `composition.syllables` 和 `input.slice`；音节区间也是 JavaScript 字符串索引。

## 数据与状态

四类数据所有者不同：

- 静态方案数据：`dictionary()`、`reverse()`、`reverseFile()`，只读且所有用户共享。
- 学习数据：`userDictionary()`。`learn()` 和 `forget()` 立即写入，不等于当前组合的原生学习事务；`userDictionary().candidate()` 输出的候选项在该事务中由 Rime 原生内存学习和删除。
- 组件状态：`store()`，小型 JSON 值，全量保存在内存，每次修改重写文件。它不是用户词典，也不是通用的 `LevelDb` 替代品。
- 组件文件：`componentData()`，位于 `js-data/` 下的方案级或用户级文件，支持按文件原子替换。它们不是 `.userdb` 数据库，不是学习数据，也不参与 Rime 的用户词典同步。

不要把大型静态表放进 `store` 或用户词典。rime-frost 的辅助码表是典型例子：约 40,000 行数据用紧凑 typed-array 索引即可；用代码数组组成的 `Map` 会占用更多内存。具体数字和边界见 [设计说明](design.zh-CN.md)。

原始读取方式可以这样对应：

```text
Lua/Memory 查询       -> dictionary() 或 userDictionary()
Lua ReverseLookup     -> reverse() 或 reverseFile()
Lua Opencc            -> opencc()
Lua 共享文本表        -> 方案静态数据，或紧凑的脚本索引
Lua 组件内状态        -> create() 闭包；小型 JSON 用 store()，文件用 componentData()
```

## 把某项能力视为缺失之前

先确认已有接口能否达到相同结果。常见变通方式如下：

| 表面需求 | 当前做法 |
| --- | --- |
| 删除或屏蔽词典条目 | 过滤器不输出即可隐藏；需要跨会话时由处理器把标记存入 `store`。真正删除仍是词典操作。 |
| 判断候选项是否已学习 | 检查 `type`（`user_table`/`user_phrase`），除非词典改写了类型名。 |
| 保存固定词、计数等小型按编码列表 | 用 `store(name)` 保存一条由多个组件共享的小型 JSON 记录；见 `sample/js/user_pin.js`。只为这种用途存在的 `LevelDb` 不会暴露。 |
| 保存较大的组件表、导出文件或计数分片 | 用 `componentData(engine, { name, scope })` 读写相对路径文本/二进制文件；支持方案或用户作用域和原子写入，不参与 userdb 同步。 |
| 过滤器重排后移动选择 | 先 `refreshNonConfirmedComposition()`，再 `context.highlight(index)`。 |
| 观察或覆盖组合模式 | 用 `engine.processor()` 包装 `ascii_composer`，需要时委托给它。 |
| 根据输入条件选择候选或复制 `popping` | 用处理器代理包装 `selector`、`speller`；`schema.selectKeys` 可写。 |
| 解析并注入依赖上下文的按键绑定 | 组合使用 `parseKey()`、`parseSequence()`、`engine.processKey()` 和 `context` 状态；内置 `key_binder` 只处理无条件按键绑定。 |

## 音节边界

Rime 的 `Phrase` 通过 `Spans` 提供音节边界。插件把 UTF-8 字节偏移转换成 JavaScript 字符串索引，并返回副本：

```text
candidate.syllables      -> Array<{ start, end }> | null
composition.syllables    -> Array<{ start, end }>
```

区间按顺序排列，左闭右开。`composition.syllables` 合并已选候选项的边界和分段边界。脚本不会拿到 `Spans`、`Phrase` 或单独的词典条目对象；只读元数据通过 `candidate.kind`、`candidate.phrase` 和 `dictionary().decode(candidate)` 获取。

## 按设计不提供的能力

- 原始 `DictEntry`、`Phrase`、`Language` 或音节 `Code` 句柄；查询返回副本，短语编码只能通过 `dictionary().decode(candidate)` 读取。
- 原始 `Memory`、`UserDb`、`LevelDb` 访问。
- 修改词典条目或取消单个候选项的学习；可以从菜单隐藏候选项。
- 穿过前一个过滤器读取改写前的内容；可使用 `source` 和当前输出。
- 通用“把候选项移到第 n 位”的接口。不同组件排序规则不同，应共享 JavaScript 辅助函数。
- `eval`/`load`、显式 GC、异步或防抖处理函数。
- 跨组件事件总线。组件之间可以共享 `engine.shared`，也可以订阅 Rime 上下文事件。

完整能力边界和 Windows 限制见 [设计说明](design.zh-CN.md) 与 [Windows ABI](windows-abi.zh-CN.md)。
