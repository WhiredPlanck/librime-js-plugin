# 移植现有组件

[English](porting.md) | 简体中文

移植应以组件行为为准，不要照搬原代码的文件结构。接口见 [JavaScript 组件 API](js-api.zh-CN.md)，可用写法见[示例组件](../sample/README.zh-CN.md)。

## 工作流程

1. 写下组件读取什么、怎样决定、输出什么、跨轮次保留什么，以及出错时怎样处理。
2. 把每项需求对应到 API。如果看起来需要原始数据库、`eval`、词典条目或异步处理函数，先看 [设计说明](design.zh-CN.md)，不要急着做变通实现。
3. 写满足行为的最小 JavaScript，用 [Node 测试宿主](testing.zh-CN.md) 测试，并把用例加入 `test/js/samples.test.js`。
4. 只有行为依赖真实词典、部署或按键路由时，再补 C++ 测试。
5. 记录与原始组件的有意差异，并更新示例文档。

先分清组件类型。**产品功能**在宿主完整时仍然需要，可以作为新增 API 的依据。**宿主限制变通**只是因为宿主缺少某项能力；应修宿主或记录限制，不要把变通方式写成契约。**打包或日志**脚本不需要组件 API。

API v2 来自对真实方案中 Lua/qjs 组件的移植。特定方案的完整移植及其数据不属于本仓库；这里每种能力只保留一个代表性示例。

## Lua 和 qjs 写法转换

| 原始写法 | 当前接口 |
| --- | --- |
| `constructor(env)` / `finalizer()` | `create({...})` / `dispose()` |
| `new Candidate(...)` 或直接修改候选项 | 普通候选数据或 `candidate.with({...})`；构造原生短语用 `dictionary().candidate(spec)`，需要学习时用 `userDictionary().candidate(spec)` |
| 生成器用 `return iter` 交回上游 | 改为 `yield* iter` |
| Lua 前导 `*`、`*T`/`*F`/`*P` 后缀 | 删除；组件类型由声明决定 |
| Lua 点号 `require` | ES module 相对导入 |
| 用 `*module*export` 让一个文件承担多个角色 | 每个组件实例对应一个模块；在 `create()` 中按 `kind` 和 `namespace` 分支（见 `sample/js/user_pin.js`），或使用 `rime.js` 的具名导出 |
| 直接写 `segment.selected_index` | 调用 `context.highlight(index)`；索引会裁剪，发出 `update` 而不是 `select`，不改变分段状态 |
| npm 依赖 | 先 vendor 或 bundle；加载器不解析裸 `node_modules` |

需要保留候选项的学习身份时，原样输出上游视图，或使用 `candidate.with(...)`；不要重建一个字段相同的新对象。同一个模块也可以承担多个角色或注册多个实例：`create({ kind, namespace })` 会同时收到两者，示例按 `kind` 分支，再从 `namespace` 读取配置；方案还可以用 `module@alias` 多次注册同一个模块。

## 能力对应

| 移植任务 | 接口 |
| --- | --- |
| 读取输入、光标、preedit、已选候选项或上屏文本 | `context` 的读取接口、`getPreedit()`、`getCandidatePreview()`、`commitHistory` |
| 遍历分段或查看组合状态 | `context.segment`、`context.segments`、`context.composition` |
| 改写候选项文本、注释、preedit 或范围 | `candidate.with({ text, comment, preedit, start, end })` |
| 预读并重排或隐藏候选项 | 过滤器接收的可迭代对象 |
| 读取方案配置，包括嵌套路径 | `config.get(path)` 和类型化读取方法 |
| 读取另一个方案或顶层配置 | `schema(id)` 返回独立的 `Schema` 快照或 `null`；以 `.` 开头的标识读取 `".default"` 等顶层文件 |
| 读取、修改并显式保存 YAML 文件 | `configFile(file)`，配合 `Config` 方法和 `ConfigFile.save()` |
| 保存组件内或同引擎共享状态 | `create()` 闭包、`engine.shared` |
| 持久化少量记录 | `store`，或自行用 `std` 管理文件 |
| 静态词典、反查、用户词典 | `dictionary()`、`reverse()`、`reverseFile()`、`userDictionary()` |
| OpenCC 文本转换 | `opencc()` 及 `convertText()`、`convertWord()`、`randomConvertText()` |
| 构造由 Rime 学习的候选项 | `userDictionary().candidate(spec)` |
| 用词典音节构造原生短语 | `dictionary().candidate({ spellings, ... })` |
| 解析按键绑定 | `parseKey()`、`parseSequence()` |
| 订阅事件、切换方案或注入按键 | `context.on()`、`engine.applySchema()`、`engine.processKey()` |
| 包装已注册的原生组件 | `engine.processor(name, { namespace })`、`engine.translator(name, { namespace })` |
| 读取音节边界 | `candidate.syllables`、`composition.syllables` |
| 读取原生候选项的查询区间 | `candidate.queryRange` |
| 读取候选项原生类别或短语元数据 | `candidate.kind`、`candidate.phrase` |
| 解码原生短语的词典音节 | `dictionary().decode(candidate)` |
| 读取或构造词典词条 | `dictionary().lookup()` 返回带 `spellings`、`commitCount` 的词条副本；短语用 `dictionary().candidate({ spellings, customCode, ... })` 构造 |

## 常见移植方式

### 候选项和原生数据

- **只改呈现。** 用 `candidate.with({ text, comment, preedit, start, end })`。改写文本或扩展候选项范围时，原词典候选项身份仍在，学习仍使用 `genuine`。
- **重放视图，不要复制字段。** 过滤器缓存候选项并在同一次调用中稍后输出时，应保留上游视图，原样或通过 `with(...)` 重新输出。把字段复制进普通对象会创建没有 `genuine`、`queryRange`、`syllables`、`kind` 和 `phrase` 的新候选项，Rime 会静默停止学习和删除原来的词。来自过滤器输入的视图在它的输出流有效期内可用；不要把它们存进 `create()` 状态或带到下一轮。

  ```js
  const held = [];
  for (const candidate of translation) {
      held.push(candidate);
      if (held.length === 4) break;
  }
  for (const candidate of held) {
      yield candidate.with({ comment: `…${candidate.comment}` });
  }
  yield* translation;
  ```

  只有在候选项本来就只用于显示、可以接受丢失原生身份时，才保存普通副本。
- **读取原生元数据。** 用 `candidate.kind` 读取具体原生类别，用 `candidate.phrase` 读取 genuine 原生短语的语言、词条权重和提交次数。两者只读；过滤器 shadow 的 `phrase` 为 `null`，`genuine.phrase` 保留数据。用 `dictionary().decode(candidate)` 以新数组取得 genuine 短语的音节，不要尝试读取原始 `DictEntry` 或 `Code`。
- **构造原生短语。** `dictionary().candidate({ text, spellings, customCode, ... })` 构造绑定到词典语言（按 Rime `Memory` 规则解析）的 `Phrase`。`spellings` 编码进词典 code，`customCode` 原样保存。`weight` 是词条权重，与候选项 `quality` 独立；`commitCount` 对应 `DictEntry::commit_count`。需要方案用户词典学习自己生成的词时，改用 `userDictionary().candidate(spec)`。
- **让 Rime 学习组件生成的词。** 用 `userDictionary(engine, { namespace }).candidate({ text, customCode, ... })` 构造，并从翻译器或过滤器输出。原生内存会在上屏时学习它，删除候选项时移除它。过滤器仍可用 `candidate.with()` 修改呈现，不会丢掉学习身份。
- **重排或隐藏。** 惰性读取上游，只保留需要的预读窗口，再按目标顺序输出；不输出任何候选项即可隐藏。组件私有状态放在 `create()` 闭包。

### 按键、组合和事件

- **包装已注册组件。** 用 `engine.processor(name, { namespace })` 或 `engine.translator(name, { namespace })`。`name` 按名称从 Rime 组件注册表查找，因此既可以是内置组件，也可以是外部原生模块，或未出现在方案链中的已注册组件。返回的句柄由脚本直接调用，不会自动注册进组件链。外部原生模块不是 JavaScript；插件不会加载它们，需要由 Rime 以兼容的 ABI 安装和加载（见 [Windows ABI](windows-abi.zh-CN.md)）。
- **处理按键和编辑组合。** 处理器可用输入编辑方法、`setInput()`、`setCaretPos()` 等仅处理器可用的操作。回注的按键会再次经过处理器链，组件要忽略自己注入的按键。
- **读取按键绑定。** `accept` 用 `parseKey()`，`send_sequence` 用 `parseSequence()`；比较 keycode 和 modifier，不要比较 `repr` 文本。
- **读取已选候选项的身份。** `context.segment.selectedCandidate` 和 `getCandidateAt(index)` 返回带 `genuine`、`with()` 的实时候选视图；`context.getSelectedCandidate()` 只返回普通副本。需要学习身份或要改写原候选项时，应使用视图。在事件回调中，除非必须赶在 Rime 推进组合之前，否则重新读取实时视图；`select` 钩子默认在 Rime 的处理器之后运行，需要前置处理时使用 `{ order: "before" }`。
- **改写后移动菜单选择。** 先调用 `refreshNonConfirmedComposition()`，再调用 `context.highlight(index)`。索引没变时 `highlight()` 返回 `false`，发出的是 `update` 而不是 `select`；它和直接给旧的 `selected_index` 赋值不同。
- **为重新编辑保留句子。** 上屏前把分段状态改回 `selected`。`reopenPreviousSegment()` 只重新打开末尾的待处理分段，不是撤销确认。
- **在分段内部截取部分上屏。** 使用 `composition.syllables` 和 `input.slice`；音节区间也是 JavaScript 字符串索引。
- **保留拆分后的组件边界。** 当一个原始模块同时承担按键处理和选择改写、而两者入口权限不同，拆成两个组件是合理设计：`sample/js/partial_commit.js` 处理 Ctrl+数字，`sample/js/select_character.js` 处理 `[`/`]`。这种拆分是有意选择，不是功能缺失。

### 词典、文件和文本转换

- **读取原生翻译器。** `engine.translator(name, { namespace })` 提供惰性迭代 `iterate(input, segment?, limit?)`，以及返回生成快照的 `query(input, segment?, limit?)`（默认最多 1,000 项）。Lua 翻译器循环如果会提前退出，或只预读少量候选项，应改用 `iterate()`：每次 `next()` 只取一个候选项，跳出循环或调用 `return()` 时立即关闭原生翻译对象；省略 `limit` 时一直运行到耗尽。结果很小，或者脚本本来就需要全部候选项时，用 `query()`。基准用例见 [性能与内存基线](benchmark.zh-CN.md)。
- **处理代理查询坐标。** 用变换后或更长的代理输入调用原生翻译器时，`candidate.start`、`candidate.end` 仍是 `context.input` 索引，供 Rime 安排位置。用 `candidate.queryRange` 配合查询字符串读取消耗的编码或填充字符，并在输出 `candidate.with({ quality })` 前自己计算质量补偿；原生质量统计的是代理输入，不会自动修正。`with()` 会保留 `queryRange`。
- **用 OpenCC 转换文本。** 在 `create()` 中用 `opencc("t2s.json")`（或其他 OpenCC 1.0 JSON 配置）打开一次并复用句柄。相对名称先查用户目录，再查共享目录下的 `opencc/`；绝对路径按原样使用，`.ini` 或缺失文件会抛错。文本没有变化时 `convertText()` 返回原文，整词没有匹配时 `convertWord()` 返回 `null`。转换器是可选功能时捕获打开错误；Lua 移植里缺少配置时通常也这样做。
- **读取另一个方案或保存 YAML 文件。** 用 `schema(id)` 获取已部署方案配置的独立快照，`schema(".default")` 读取 `default.yaml` 等顶层文件。方案不可用时返回 `null`，也不影响引擎。组件自己的 YAML 文件用 `configFile(file)` 打开，修改后显式调用 `save()`，以原子替换方式写回。相对路径只在 `<userDataDir>/` 下解析，绝对路径按原样使用；文件不存在时从空配置开始，已有文件是非法 YAML 时抛错。其他写入者改过文件后要重新打开。`installation.yaml` 仍用只读的 `getInstallationId()`。
- **不用 `eval` 求值计算器输入。** 插件没有字符串求值 API；改用有界白名单解释器。`sample/js/calculator_translator.js` 使用 `sample/js/utils/expression.js` 提供的安全 JavaScript 表达式子集，语法、限制和安全规则见[安全的 JavaScript 表达式](expression.zh-CN.md)。其他语法可以引入自己的解析器。使用私有递归下降解析器或旧键名 `showPrefix` 的旧计算器移植，应迁移到这套求值器和 snake_case 的 `show_prefix` 配置。
- **明确保留学习行为。** JavaScript 直接生成的普通候选项不会被 Rime 学习。需要 Rime 学习组件生成的词，并支持原生删除和撤销时，用 `userDictionary().candidate(spec)`；要禁止某个已有候选项被学习时，从菜单中隐藏它，不要尝试取消单个词条的学习。原生学习还要求方案中存在记忆组件，并且遵守 `private_mode`。

### 持久化组件数据

小型 JSON 状态用 `store(name)`。静态表作为方案的词典或反查文件；学习内容用 `userDictionary()`。如果原组件只是用 `LevelDb` 保存自己的记录（例如按编码保存的固定词列表），数据不大时可以用 `store()`，较大或按文件组织时用 `componentData(engine, { name, scope })`。它不能访问 Rime 的用户词典数据库，也不必模仿 `.userdb` 的同步格式。

仓库里的示例覆盖三种规模：

- `sample/js/user_pin.js` 把固定词表存成一条 `store()` 记录，由处理器、过滤器和翻译器共享。记录要小，因为每次修改都会重写整个文件。
- `sample/js/sharded_pins.js` 用方案级 `componentData()` 保存哈希分片，两个角色通过 `engine.shared` 共用缓存。
- `sample/js/input_stats.js` 用用户级 `componentData()` 按日分片，跨安装汇总统计。

当前安装名用 `getInstallationId()` 读取，不要在 JavaScript 中自行解析 `installation.yaml`，也不要用 `userId`。`getInstallationId()` 每次调用都会重新读文件，没有可用 ID 时返回 `null`。

具体的文件模式（随方案分发的表、二进制缓存、原子替换、保留格式的 YAML 修改和需要同步的用户词典记录）见[文件、静态数据与缓存](files.zh-CN.md)。

## 数据与状态

四类数据归不同所有者：

- 静态方案数据：`dictionary()`、`reverse()`、`reverseFile()`，只读，所有用户共享。
- 学习数据：`userDictionary()`。`learn()` 和 `forget()` 立即写入，不属于当前组合的原生学习事务；`userDictionary().candidate()` 输出的候选项在该事务中由 Rime 原生内存学习和删除。
- 组件状态：`store()`，小型 JSON 值，全部放在内存中，每次修改重写文件。它既不是用户词典，也不是通用的 `LevelDb` 替代品。
- 组件文件：`componentData()`，`js-data/` 下的方案级或用户级文件，支持按文件原子替换。它们不是 `.userdb` 数据库，不是学习数据，也不参与 Rime 的用户词典同步。

要在本地文件和同步数据之间做选择：`store()` 和 `componentData()` 只留在当前设备。记录类似词条、需要跟随用户通过 Rime 同步时，应通过 `userDictionary()` 放进专门的用户词典（例如预测历史）；userdb 格式和合并规则由 Rime 管理，设计键、编码和计数时要考虑这种合并，不能把它当作任意 JSON 存储。

不要把大型静态表放进 `store` 或用户词典。一个约 40,000 行的辅助码表就是典型例子：数据用紧凑 typed-array 索引即可；用代码数组组成的 `Map` 会占用更多内存。具体数字和边界见 [设计说明](design.zh-CN.md)。

原始读取方式可以这样对应：

```text
Lua/Memory 查询       -> dictionary() 或 userDictionary()
Lua ReverseLookup     -> reverse() 或 reverseFile()
Lua Opencc            -> opencc()
Lua 共享文本表        -> 方案静态数据，或紧凑的脚本索引
Lua 组件内状态        -> create() 闭包；小型 JSON 用 store()，文件用 componentData()
```

## 把某项能力视为缺失之前

先确认已有接口能不能达到相同结果。常见替代做法如下：

| 表面需求 | 当前做法 |
| --- | --- |
| 删除或屏蔽词典条目 | 过滤器不输出即可隐藏；需要跨会话时，由处理器把标记存入 `store`。真正删除仍是词典操作。 |
| 判断候选项是否已学习 | 检查 `type`（`user_table`/`user_phrase`），除非词典改写了类型名。 |
| 保存固定词、计数等小型按编码列表 | 用 `store(name)` 保存一条由多个组件共享的小型 JSON 记录，见 `sample/js/user_pin.js`。只为这种用途存在的 `LevelDb` 不会暴露。 |
| 保存较大的组件表、导出文件或计数分片 | 用 `componentData(engine, { name, scope })` 读写相对路径下的文本或二进制文件；支持方案和用户作用域、原子写入，不参与 userdb 同步。 |
| 过滤器重排后移动选择 | 先调用 `refreshNonConfirmedComposition()`，再调用 `context.highlight(index)`。 |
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

- 原始 `DictEntry`、`Phrase`、`Language` 或音节 `Code` 句柄。查询返回副本，短语编码只能通过 `dictionary().decode(candidate)` 读取。
- 原始 `Memory`、`UserDb`、`LevelDb` 访问。
- 修改词典条目，或取消单个候选项的学习。可以从菜单中隐藏候选项。
- 穿过前一个过滤器读取改写前的内容。可以使用 `source` 和当前输出。
- 通用的“把候选项移到第 n 位”接口。不同组件的排序规则不同，应共享 JavaScript 辅助函数。
- `eval`/`load`、显式 GC、异步或防抖处理函数。
- 跨组件事件总线。组件之间可以共享 `engine.shared`，也可以订阅 Rime 上下文事件。

完整能力边界和 Windows 限制见 [设计说明](design.zh-CN.md) 和 [Windows ABI](windows-abi.zh-CN.md)。
