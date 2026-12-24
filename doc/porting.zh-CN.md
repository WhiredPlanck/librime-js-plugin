# 移植现有组件

[English](porting.md) | 简体中文

API v2 的设计参考了 rime-ice、sbsrf 和万象的 Lua 组件。脚本能运行，只能证明 API 足以表达这些功能，不能证明原脚本中的每种做法都值得进入 API。有些组件是在绕过宿主限制，有些则把自身设计问题带进了实现。

移植时应先提取行为规范，再决定怎样实现。完整移植及测试位于语料库旁的 `lua-ports/`，本仓库按能力保留代表性示例。

## 移植流程

1. 阅读原组件，写下规范：读取什么、怎样决定、输出什么、跨轮次保留什么、失败时怎样处理。
2. 把每项需求对应到 [JavaScript 组件 API](js-api.zh-CN.md)。如果似乎需要原始数据库、`eval`、配置落盘、词典条目或异步处理函数，先查 [设计说明](design.zh-CN.md)，不要直接寻找绕过方法。
3. 按规范写最小 JavaScript 实现，并用 [Node 测试宿主](testing.zh-CN.md) 添加测试。示例测试在 `test/js/samples.test.js`。
4. 只有依赖真实词典、部署或按键路由的行为才增加 C++ 测试。
5. 与原组件比较行为。有意保留的差异写进文件头注释或本文表格。
6. 更新 `sample/README.md` 和本文的样本表。

规范应描述用户可见规则，而不是数据结构。例如 `postpone` 的规范是“曾在较短编码下排在首位的词，不应排在新首选项之前”，不是“建立码长到词语的映射”。

## 判断组件属于哪一类

| 类型 | 判断问题 | 对 API 的意义 |
| --- | --- | --- |
| 产品功能 | 即使宿主没有限制，这个行为仍然需要吗？ | 其需求可以作为新增 API 的依据 |
| 宿主限制变通 | 组件是否只因为宿主缺少某项能力而存在？ | 修宿主或记录限制，不要把变通方式固化成契约 |
| 打包或日志 | 它处理的是路径、打包、日志或 Lua GC，而不是输入行为吗？ | 不需要新增组件 API |

样本按注册组件计数，不按文件计数。同一文件可以根据 `kind` 注册多个组件。Lua 的 `*T`、`*F`、`*P` 角色后缀不属于 JavaScript 契约，移植配置时删除。

原运行时无法表达的需求不会出现在样本中，需要单独列出。每项新增接口还要计入生命周期处理、Windows 导出、误用方式和维护成本；只有能消除一整类变通做法时才值得加入。

## Lua 和 qjs 写法怎样转换

qjs 的类写法与当前 API 有以下对应关系：

| qjs | 当前 API |
| --- | --- |
| `constructor(env)` | `create({...})` |
| `finalizer()` | `dispose()` |
| `new Candidate(...)` | 普通候选数据，或 `candidate.with({...})` |
| 直接修改候选项字段 | `candidate.with({...})` |

生成器有一个容易漏掉候选的差异：qjs 中可能用 `return iter` 交回上游剩余部分；当前 API 必须写：

```js
yield* iter;
```

如果只 `return iter`，菜单剩余部分会被丢弃。

当前加载器不解析裸 `node_modules` 包。原组件依赖 npm 包时，需要 vendor 或先 bundle。这是编写和打包步骤，不是宿主新增的词典能力。

## 样本结论

三个主要样本集共注册 57 个组件：47 个产品组件、7 个宿主限制变通组件、3 个打包或日志组件。

| 样本集 | 本仓库代表示例 | `lua-ports/` 中的完整移植 | 未移植内容 |
| --- | --- | --- | --- |
| rime-ice | 日期、数字、计算器翻译器；大小写、空格、纠错、英文降权、T9、UUID、选择过滤器；农历 | 同一批组件对真实词典和反查库运行 | `force_gc`，属于打包相关 |
| sbsrf | 数字、日期时间、选择键注释 | 日期时间、数字、选择键；postpone、笔画、部首、emoji、固定短语、笔画反查；两个回填处理器；按键绑定；hint；auto_length；selector、ascii_composer、popping | `utils/calculator`，依赖 `eval` |
| 万象 | 数字、随机、Unicode、英文大小写 | 数字转换、随机工具、Unicode、按键绑定、方案切换、候选和字符集过滤、符号表、super_english、自定义短语、注释预编辑、自动组词、上下文重排、输入统计、super_sequence、unicode_conversion | 两个音节边界组件已移植；两个 `super_` 脚本只分析并部分提取；两个构建期表；三项移植决定 |

目前剩余的未移植项都有明确原因，不是等待继续照抄脚本的任务列表。

### 万象的两个大型组件

`super_processor` 和 `super_lookup` 只做了分析，没有完整移植。它们依赖特定移动键盘、固定双拼表、声调数字和拼写变换规则，只提取不依赖方案的部分。

| 脚本 | 已提取 | 留在方案中的部分 |
| --- | --- | --- |
| `super_processor` | 小键盘映射、翻页计算、菜单保护，见 `sample/js/numpad_select.js` | 字母选择与 `key_binder` 重复；快捷符号、重复键和退格限制、偶数编码辅助码边界都依赖万象移动键盘和双拼规则 |
| `super_lookup` | 按 `composition.syllables` 切分输入，再匹配候选项反查编码的思路，`force_upper_aux` 使用了同类方法 | 声调数字、`charset_filter`、`speller/algebra` 和纠错扫描依赖万象方案及数据，做成示例会变成万象模拟器 |

## rime-frost 辅助码移植

参考实现是 `gaboolic/rime-frost` master 的 `lua/aux_lookup_filter.lua`。它读取 `char=code` 表，还注册逐字处理器；旧 `lua/search.lua` 通过 `Memory` 和 `ReverseLookup` 访问词典。

`HuangJian/rime-frost@hj/js`（提交 `67409d5`）是 qjs 移植，在 `rime_frost.custom.yaml` 中注册 20 个组件：4 个处理器、10 个过滤器、7 个翻译器，其中 `shortcut` 承担两种角色。

| 分组 | 组件 | 处理结果 |
| --- | --- | --- |
| 两边都有 | `autocap_filter`、`calculator`、`date_translator`、`is_in_user_dict`、`long_word_filter`、`lunar_translator`、`number_translator`、`pin_cand_filter`、`reduce_english_filter`、`select_character`、`unicode_translator` | 收录到 `sample/js/` 并添加测试 |
| 原始辅助码查询 | `aux_lookup_filter.lua`、`search.lua` | 过滤部分移植到 `sample/js/aux_lookup_filter.js`；`search.lua` 对应 `dictionary()` 和 `reverse()` |
| qjs 新增 | `en2cn`、`cn2en_pinyin` | 不属于原方案结构，未移植 |
| qjs 改写 | `search.filter`、`charset_filter`、`help_menu`、`pairs`、`shortcut`、`slash`、`sort_by_pinyin` | `pairs.js`、`sort_by_pinyin.js` 已收录，其余五个未移植 |
| 非组件 | `benchmark.filter`、`bundle.js` | 诊断和构建工具 |

qjs 改写本身没有超出当前接口：`pairs`、`shortcut` 使用 `std`/`os`；`slash` 用 `getCandidateAt(i + 1)` 取代 `segment.candidateSize`；`help_menu` 可读取 `rime.version` 和 `rime.distribution`。

原辅助码表 `lua/aux_code/moqi_aux_code.txt` 有 40,502 行，约 `298 KiB`。候选项中只要有一个字符的编码以输入辅助码开头即可匹配；两个字母的辅助码也可以跨字符匹配子序列。

当前示例使用 `std.loadFile` 惰性读取同一文本，普通组合不会加载它。加载后建立排序码点索引，使用 typed array 和紧凑字符串，把常驻内存控制在约 `2 MB`，而 `Map` 方案约需 `15 MB`。

原项目的 `char_processor` 和选择时输入清理没有移植。当前示例处理词组和句子，单字路径仍由 `table_translator@frost_aux` 负责。`SampleTest.AuxLookupFilter` 覆盖文本映射路径。

qjs 分支新增的 `en2cn`、`cn2en_pinyin` 和 code→word 的 `search.filter` 不等于原方案的中英互译。原功能由 `chinese_english` OpenCC simplifier、两个 OpenCC 文本表和 `en`/`cn_en` 词典共同实现，因此没有按 qjs 改写移植。

辅助码表是静态方案数据，不能放进用户词典或 `store`：

- 用户词典会为每个用户复制数据，并进入备份、同步和学习结果。
- `store` 是面向少量组件状态的全量文件映射。
- `LevelDb` 是用户词典后端，不是通用只读表接口。

## 已有能力对照

| 需求 | rime-ice | sbsrf | 万象 | 当前接口 |
| --- | --- | --- | --- | --- |
| 读取输入、光标、预编辑、已选项、上屏文本 | 有 | 有 | 有 | `context`、`getPreedit`、`getCandidatePreview` |
| 遍历分段和组合 | 少量 | 有 | 有 | `context.segment`、`context.segments`、`context.composition` |
| 改写文本、注释、预编辑 | 有 | 有 | 有 | `candidate.with({ text, comment, preedit })` |
| 预读、重排或抑制候选项 | 有 | 有 | 有 | 过滤器的单向候选序列 |
| 读取嵌套方案配置 | 有 | 有 | 有 | `config.get(path)` 和类型化 getter |
| 跨轮次保留状态 | 有 | 有 | 有 | `create()` 闭包 |
| 同引擎组件共享状态 | 试验 | 无 | 有 | `engine.shared` |
| 跨进程保存小记录 | 冷词表 | 文件表 | 学习记录 | `store`、`std` |
| 静态词典和反查 | search | 查询过滤器 | 多个组件 | `dictionary()`、`reverse()`、`reverseFile()` |
| 用户词典查询和学习 | search | 无 | 有 | `userDictionary()` |
| 读取每个分段的已选候选项 | 无 | 无 | 有 | `segment.selectedCandidate`、`segment.getCandidateAt` |
| 解析方案按键和 `send_sequence` | 按键绑定 | 按键绑定 | 按键绑定 | `parseKey`、`parseSequence` |
| 观察事件、切换方案、回注按键 | 有 | 无 | 有 | `context.on`、`engine.applySchema`、`engine.processKey` |
| 包装内置引擎组件 | 无 | ascii_composer、selector、popping | custom_phrase 等 | `engine.processor()`、`engine.translator()` |
| 读取音节边界 | 无 | 无 | 四个组件 | `candidate.syllables`、`composition.syllables` |
| 从词典条目构造候选项 | 无 | 无 | 无 | 不提供词典条目类型 |

## 典型移植决策

### 改写显示但保留身份

- `autocap_filter` 根据输入大小写改写文本，排除含空格、非 ASCII 或文本与编码不匹配的候选项。只需 `with({text})`，不再重建候选项。
- `corrector` 根据注释中的读音和文本查表，再改写注释。原实现写穿 genuine candidate；移植使用 `with({comment})`。候选项没有直接暴露拼音，只能解析显示注释，这是已接受的限制。
- `super_filter` 需要识别 `simplifier` 改写前的类型，使用 `source`；可见注释仍通过 `with({ comment })` 修改。
- `en_spacer` 读取最后一项上屏历史，在相邻英文词之间加空格，使用 `commitHistory` 和 `with({text})`。

### 重排和抑制

- `long_word_filter` 保留前 `idx-1` 项，把至多 `count` 个长词提升到 `idx`，其余顺序不变。可迭代上游加脚本缓冲区已经足够，不需要宿主排序原语。
- `pin_cand_filter` 根据输入、`preedit` 和配置列表置顶，处理带空格编码的简写，并保留编码等于整个输入的候选项。原实现 396 行，大量代码用于重建候选项；移植后保留身份。
- `reduce_english_filter` 根据输入、`preedit`、文本和 `type` 延后列表中的英文单词，但不动短语、不含字母的候选项和 `user_table`。
- `cold_word_drop` 隐藏已标记的 `(code, text)`，处理器负责标记并持久化。过滤器不输出即可完成隐藏，`store` 保存标记；不需要通用删除 API。
- `postpone` 在开关开启且光标位于末尾时，记住各码长的首选项，并在较长编码下调整再次出现词的位置。状态放在组件闭包。

### 按键和组合编辑

- `select_character` 取已选候选项的首字或末字，上屏后把剩余文本重新送入输入，使用选择结果、上屏文本、光标、输入编辑和按键事件。
- `editor` / `sp_editor` 的通用部分是把已确认分段改回 `selected`，让 Rime 编辑器继续处理；方案特定的拼音计算不进入公共示例。通用部分见 `sample/js/confirmed_prefix.js`。
- 两个样本集的 `key_binder` 都需要按输入正则决定绑定是否执行。内置 `key_binder` 已能处理字面按键到序列的绑定，新增部分是输入条件，不需要新的宿主对象。使用 `parseKey`、`parseSequence`、`engine.processKey` 和配置映射。
- `partial_commit` 按 `composition.syllables` 决定上屏部分，保留剩余输入；原实现的 `[`/`]` 功能由 `select_character` 承担。
- `force_upper_aux` 根据音节边界和反查编码逐次锁定辅助码，BackSpace 解锁；通过更新事件记住各音节数下首次出现的候选项。使用 `composition.syllables`、`reverse()`、`context.on` 和处理器专用的 `setInput`。万象原来的 `is_special_mode` 判断改成末段标签测试。

## 宿主限制变通的复核

| 组件 | 原先看似缺少的能力 | 复核结论 |
| --- | --- | --- |
| `cold_word_drop` | 删除词典条目 | 实际只需隐藏候选项并保存组件标记 |
| `is_in_user_dict` | “已学习”布尔标志 | `type` 中的 `user_table`、`user_phrase` 已能回答；词典改名时会变脆弱 |
| sbsrf `ascii_composer` | 观察或覆盖组合模式 | 通过 `engine.processor("ascii_composer", …)` 委托原生组件 |
| sbsrf `selector` | 根据输入条件换选择键 | 使用处理器代理和可写的 `schema.selectKeys` |
| sbsrf `popping` | 让原生 `speller` 弹出分段 | 通过处理器代理 |
| 两个 `key_binder` | 新按键对象 | 实际需要输入条件、Rime 按键解析和按键回注 |
| 万象 `custom_phrase` | 从脚本构造词典翻译器 | 通过 `engine.translator("script_translator", { namespace })` 取得原生候选项 |

早期按“涉及缺失能力的文件”统计得到 9 个变通组件；按注册组件重新核对后是 7 个。这也是从行为规范而不是搜索命中出发的原因。

## 音节边界

Rime 用 `PhraseSyllabifier` 生成 `Spans` 顶点。脚本翻译器从音节图重建边界，表翻译器按词长计算。librime-lua 通过 `Segment:spans()` 和 `Composition:spans()` 暴露结果。

`Spans::vertices()` 已提供所需顶点，插件可以使用：

```cpp
const an<Candidate> genuine = Candidate::GetGenuineCandidate(candidate);
const auto vertices = As<Phrase>(genuine)
                          ? As<Phrase>(genuine)->spans().vertices()
                          : vector<size_t>{genuine->start(), genuine->end()};
```

`Phrase::spans()` 和 `Spans::vertices()` 都是头文件内联，`Candidate::GetGenuineCandidate` 已导出。`src/compat/spans.cc` 负责隔离 gear 头文件，并为非 `Phrase` 候选项返回一个覆盖自身范围的区间。

插件把字节偏移转成 JavaScript 索引：

```text
candidate.syllables      -> Array<{ start, end }> | null
composition.syllables    -> Array<{ start, end }>
```

区间按顺序排列，左闭右开。`composition.syllables` 合并已选候选项和分段边界。两者都是副本，不暴露 `Spans` 或 `Phrase`。

没有采用直接暴露内部对象、用导出的 `Prism` 和 `Syllabifier` 重建 `ScriptSyllabifier`，或新增 `RIME_DLL` 自由函数。重建会复制 Rime 的 DFS 和纠错规则；内联路径通过后，新增导出也没有必要。

## 五个最小试验

`test/spec_test.cc` 包含只按规范实现的五个试验，全部通过：

| 试验 | 对 API 的验证 | 结果 |
| --- | --- | --- |
| 纠错表改写读音 | 改显示并保留身份 | `with({comment})` 足够，不需要写穿 genuine |
| 把候选项提升到固定位置 | 预读和排列 | 生成器加缓冲区足够 |
| 跨重启隐藏已标记词 | 抑制和持久化 | 不输出即可隐藏，`std` 加 JSON 可持久化；正式移植使用 `store` |
| 根据输入执行按键序列 | 条件匹配和 Rime 按键语法 | `parseKey`、`parseSequence`、`engine.processKey`、配置映射 |
| 让已确认分段重新可编辑 | 已确认位置和状态写入 | `confirmedPos`、`setStatus` |

这些试验确定或修正了列表索引 `@0`、候选来源类型 `source`、`confirmedPos`、`parseKey`、`parseSequence` 和 `config.get()` 映射读取。

## 不进入 API 的需求

| 需求 | 决定 |
| --- | --- |
| 词典条目对象 | 不暴露；`corrector` 继续从注释提取读音 |
| 穿过前序过滤器读取原始文本和注释 | 不提供；只暴露核心也需要的来源类型 `source` |
| 删除或抑制词典条目 | 过滤器负责隐藏，真正删除属于词典层 |
| 取消单项学习 | 不提供，需要词典层 |
| 声明式菜单排序 | 各组件规则不同，公共辅助代码放在 JavaScript 库 |
| 异步或防抖工作 | 不提供；翻译器响应按同步方式构造 |

以下内容也未移植：

| 组件 | 原因 |
| --- | --- |
| 万象 `super_tips` | 需要把文本编译成提示表，属于构建期数据 |
| 万象 `super_replacer` | 需要编译 1730 行替换表，同样是构建期数据 |
| 万象 `super_calculator` | 需要表达式解析器，不是宿主能力 |
| 万象 `shijian` | 节日数据推迟到确有方案需要时再移植 |
| 万象 `version_display` | 打印项目版本，属于打包 |
| sbsrf `utils/calculator` | 使用 `eval` 执行 Lua 表达式；rime-ice 示例改用解析器 |
| rime-ice `force_gc` | JavaScript 引擎管理自己的堆 |

框架组合最终采用两个有明确类型的代理，而不是通用 `component(kind, name)`。代理行为由 `test/gear_api_test.cc` 固定。Windows 外部插件仍受上游加载器 stub 阻塞；ABI guard 当前是手动检查。
