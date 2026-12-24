# 设计说明

[English](design.md) | 简体中文

本文记录 API v2 的设计取舍。组件实际可用的接口以 [JavaScript 组件 API](js-api.zh-CN.md) 为准；移植案例和样本统计见 [移植现有组件](porting.zh-CN.md)。

## 只暴露组件需要的语义

输入方案可以注入四类组件：

| 组件 | 处理函数 | 工作 |
| --- | --- | --- |
| 翻译器 | `translate(input, segment)` | 生成候选项 |
| 过滤器 | `filter(translation)`，可选 `tagsMatch(segment)` | 改写候选序列 |
| 处理器 | `process(key)` | 处理按键 |
| 分段器 | `segment(segmentation)` | 识别分段 |

API 围绕这四个入口设计，不复制 librime 的 C++ 类图。脚本得到普通数据、可迭代对象或有明确有效期的视图，不直接持有 librime 对象。

因此，`Menu`、`Translation`、候选项子类、`Memory`、`UserDb`、`LevelDb`、`Service`、`Session` 和 `Deployer` 不会作为脚本对象出现。词典、反查、用户词典、拼写变换和组件存储分别由窄接口承载：

- `dictionary()`
- `reverse()` / `reverseFile()`
- `userDictionary()`
- `projection()`
- `store()`

如果照搬 librime-lua 的对象图，librime 的内部表示也会成为脚本契约，后续升级会受到对象所有权、生命周期和 ABI 的共同约束。

过滤器接收上游候选序列，是因为移植样本中四个排序过滤器需要预读，两个显示过滤器只需要逐项改写；可迭代对象同时覆盖这两种情况。`tagsMatch(segment)` 保持独立，因为 rime 在菜单建立前就会调用 `Filter::AppliesToSegment`，而且 sbsrf 的 15 个过滤器中有 9 个按标签限定作用范围。

## 状态放在哪里

一个进程只有一个 JavaScript 运行时，模块顶层状态也由整个进程共享。这与 Lua 模块的情况相似：样本中有 31 个文件把可变状态放在模块级表中，23 个文件在 `init` 中写入、在 `func` 中读取。两个方案使用同一模块时，模块级状态会相互影响。

API 按状态的所有者划分存放位置：

| 位置 | 生命周期 | 适用状态 |
| --- | --- | --- |
| 模块顶层 | 整个进程 | 所有实例有意共享的状态 |
| `create()` 闭包 | 单个组件实例 | 缓存、已解析配置、组件私有记录 |
| `engine.shared` | 同一引擎最后一个组件销毁前 | 同一引擎内多个组件共享的状态 |

`engine.shared` 不持久化，也不跨引擎共享。

## 三类数据不能混用

| 数据 | 例子 | 所有者和生命周期 | 接口 |
| --- | --- | --- | --- |
| 静态词典 | 方案的 `prism`、`packs`、反查表 | 方案所有；只读、用户共享、部署时重建 | `dictionary()`、`reverse()`、`reverseFile()` |
| 用户词典 | 学习的词、词频、自定义短语 | 用户所有；可写、跨重启和同步保留 | `userDictionary()` |
| 组件存储 | 计数器、上次使用的值、去重集合 | 组件所有；可写、跨重启保留，不参与学习 | `store()` |

静态表不应写进用户词典。那样会为每个用户复制一份，在首次运行时写入，进入备份和同步，并与学习结果混在一起。

rime-frost 的辅助码表有 40,502 行 `char=code`，随方案分发，运行时从不修改。示例惰性读取它，并建立排序码点索引：两个 typed array 加一段紧凑字符串。常驻内存约 `2 MB`，构建索引时峰值接近 `6 MB`；改用保存代码数组的 `Map`，约需 `15 MB`。

这也说明源文件大小不能直接代表 JavaScript 堆开销。`298 KiB` 文本经 `std.loadFile` 读入，再展开成约 40,000 项的 `Map`，可能占约 `15 MB`。文件-backed 的静态词典和反查表则不需要占用等量 JavaScript 堆。

`store` 会把整个 JSON 文件读进 C++ 映射，`entries()` 再把各值解析回 JavaScript。每次修改还会重写文件。它适合按行计数的小状态，不适合按兆字节计的大表。

`LevelDb` 是 `UserDb` 通过 `db_class`/`db_type` 选择的后端，负责用户词典的元数据、恢复和事务。它没有 `RIME_DLL` 导出，也不是通用键值存储，所以脚本接口停在 `userDictionary()`。

## 模块解析与配置隔离

方案使用 `<class>@<specifier>` 声明组件，第二个 `@` 可以指定实例别名。

裸名称按“用户方案、共享方案、用户扁平目录、共享扁平目录”的顺序查找。用户覆盖文件必须与被覆盖文件处于同一作用域，这样模块标识和配置路径都不会改变。扁平文件是有意的全局组件，不会遮蔽方案目录中的同名文件。

解析后有两个名称：

- **模块标识 `name`**：解析路径相对 JS 根目录的形式，用作日志标签和默认候选项 `type`。
- **配置命名空间 `namespace`**：实例别名；没有别名时等于模块标识。

方案作用域默认进入模块标识，因此两个方案各自的 `date_translator.js` 不会读取同一份配置。同一模块的两个实例可以使用不同别名，分别读取配置，同时共享模块顶层状态。

显式路径可以引用另一个方案目录中的文件，但这会耦合两个方案，只适合一起发布的方案族。越出查找根目录的路径只保留文件名，因为完整路径无法作为配置键。

模块缓存以规范路径为键。同一文件的不同写法共享模块实例；两个方案目录中的同名文件是不同文件，也是不同模块实例。

ES module 取代 Lua 的 `require`。模块内的相对导入以当前文件为基准，辅助模块因此不必在每个方案中复制一份。Lua 的点号模块名、前导 `*`、`*T`/`*F`/`*P` 后缀都不进入新契约。

## 候选项身份决定学习是否有效

Rime 判断已选候选项能否参与学习时，会找到包装下的原始候选项，并检查它是否仍是可识别的 `Phrase`：

```cpp
auto phrase = As<Phrase>(Candidate::GetGenuineCandidate(selected));
bool recognized = Language::intelligible(phrase, this);
```

如果过滤器只读取字段，再构造新的 `SimpleCandidate`，这个检查就会失败。API v1 正是这样做的，导致经过过滤器的候选项丢失原生学习身份。

API v2 改为候选项视图。视图指向 Rime 的候选项，通过原型 getter 暴露字段；过滤器用 `candidate.with({...})` 创建保留同一身份的新视图。

这与 JavaScript 对宿主对象的通常处理一致：展开 `Date`、`Map` 或 DOM 节点不会保留原对象身份，修改副本需要专门的方法。展开候选视图只会得到普通对象，缺少 `text` 时会报错，并在错误信息中提示使用 `with()`。

`with()` 可以覆盖 `text`、`comment`、`type`、`preedit` 和 `quality`：

- `start`、`end` 表示候选项在原分段中的位置，学习也依赖它们。修改范围属于重新翻译，不应由过滤器完成；需要新范围时应输出新候选项。
- `quality` 是排序权重，不是位置，可以在保留词典条目的前提下调整。
- `type` 是 Rime 用来决定行为的类型标签，可以改写。`source` 保留改写前的类型。
- `genuine` 返回包装下的原始候选项，只读。过滤器不需要写穿到其他过滤器的输出。

`type` 不是对象身份，也不是 C++ 类名。内置组件会用它决定自动选择、标点、组词和排序等行为：

| 组件 | 对 `type` 的使用 |
| --- | --- |
| `speller` | 只对 `table` / `user_table` 自动选择 |
| `single_char_filter` | 只重排这两种类型 |
| `simplifier` | 跳过 `excluded_types` 中的类型 |
| `table_translator` | 从 `table`、`user_table`、`sentence` 构造短语 |
| `punctuator` | 只有 `"punct"` 按标点处理 |
| `contextual_translation` | 按连续 `type` 分组 |
| `schema_list_translator` | 使用 `unfold`、`switch` |
| `commit_history` | 合并相邻同类型记录 |

同一个 `Phrase` 可以是 `"table"` 或 `"phrase"`，`Sentence` 固定为 `"sentence"`，`ShadowCandidate` 则携带创建者指定的类型。身份属于对象本身，不属于标签。

脚本新建的字符串或普通对象只是输出数据，不参与原生学习。`getSelectedCandidate()` 同样返回普通数据，因为它不会再被输出回当前候选序列。

## 配置读取和写入

`config.get(path)` 返回 JavaScript 值，列表递归转成数组，映射递归转成对象。类型化 getter 保留用于精确读取。脚本拿不到 `ConfigItem` 节点，也就不能跨重载持有配置节点引用。

列表项的规范路径使用 `@0`。`get()` 还接受 JavaScript 数组风格的裸 `0`，避免同一个列表在两种读取接口中使用不同索引规则。

映射通过 C API 的 `config_begin_map`、`config_next`、`config_end` 遍历。共享构建不导出 `ConfigMap::begin`/`end`，而 C API 在 `rime.dll` 内遍历同一棵树，因此 Windows 也能链接。

配置写入只修改内存中的配置树。组件无法定义部署、include 和重载的执行顺序，所以 API 不提供写回磁盘。

## 组合操作的调用边界

`Context` 本身已导出，绑定成本较低。API v2 不提供无法明确管理所有权的 `setComposition`、`menu` 和 notifier 访问器，整个组合通过只读视图暴露。

组合操作按效果分组：

| 分组 | 操作 | 原因 |
| --- | --- | --- |
| 不重新计算 | `select`、`deleteCandidate`、`confirmCurrentSelection`、`deleteCurrentSelection`、`beginEditing`、`clearTransientOptions` | 只触发选择、删除等信号，或不发信号 |
| 可能重新计算 | `pushInput`、`popInput`、`deleteInput`、`clear`、`highlight`、`setOption`、`setProperty` | 触发更新，可能开始新一轮组合 |
| 处理器或选项/属性回调 | `refreshNonConfirmedComposition`、`clearNonConfirmedComposition` | 同步重新计算，不能在翻译器、过滤器或分段器遍历当前轮次时调用 |
| 仅处理器 | `setCaretPos`、`setInput`、`clearPreviousSegment`、`reopenPreviousSegment`、`reopenPreviousSelection`、`abortComposition` | 现有移植只在按键边界需要这些操作 |

`update` 回调已经位于 `Compose` 内，也不允许调用同步重新计算接口。选项或属性回调可以在结束时刷新一次，例如万象的 `charset_filter`。

`context.composition` 提供分段、末段、空状态、当前范围和 `syllables`，但不提供替换组合或访问菜单内部对象的入口。`syllables` 是半开区间普通数组，由已选候选项边界和分段边界合并而成，脚本不会拿到 `Spans` 或 `Phrase`。

当前分段使用可写视图，而不是 `Composition::back()` 返回的裸指针。后者指向可能重新分配的 vector。视图只在当前调用有效，过期访问会抛出定义明确的错误。

## 事件和句柄的生命周期

Rime 的 notifier 是 `boost::signals2` 信号。脚本用 `context.on(name, callback)` 订阅，得到带 `off()` 的订阅对象。

- 组件销毁时自动退订，忘记调用 `off()` 不会留下订阅。
- 回调抛错会被记录并吞掉，不能让异常穿过 Rime 的 C++ 栈。
- `update` 回调可能重入。
- 没有独立 `Connection` 对象，也不能脱离组件订阅。

API v1 的 `WrapBorrowed` 只依赖“不要保存对象”的文档约定，无法阻止 use-after-free。API v2 给句柄加有效期标志，所有者销毁时清除标志，之后调用会抛错，而不是访问已释放内存。

JavaScript 调用由宿主串行化。嵌套调用使用递归互斥锁，只有最外层入口设置超时截止时间，因此脚本可以回调引擎。

## 按键由 Rime 解析

方案中的按键使用 Rime 自己的名称，例如 `space`、`Control+j` 和反引号。脚本不应复制一份按键名称表，也不能只比较 `repr`：反引号解析后的规范名称是 `grave`。

`parseKey()` 使用 Rime 的按键表，脚本比较 `keycode` 和 `modifier`。`parseSequence()` 使用 Rime 的 `KeySequence` 解析器，覆盖裸字符、花括号按键名和修饰键。早期移植曾把多字符按键名拆成一列字母，这正是复用解析器要避免的问题。

## Windows ABI 边界

这里有两层边界：脚本到插件的 API，以及插件到 librime 的链接符号。

Windows 的 `rime.dll` 只导出标记为 `RIME_DLL` 的符号及标记类的内联成员。合并构建没有这条边界；独立插件 DLL 或链接 `rime.lib` 的测试程序则会跨越它。

`TagMatching`、`ConfigMap` 迭代器、`Composition` 辅助方法和 `Menu` 等符号未导出。需要这些符号的接口无法同时支持两种构建模式。处理规则是：

> 不公开依赖未导出符号的接口。应基于公开头文件增加适配层，或先在上游导出所需符号。

包含 gear 头文件并非一律不可行。`compat/spans.cc` 使用的 `Phrase::spans()` 和 `Spans::vertices()` 都是头文件内联，所需的 `Candidate::GetGenuineCandidate` 已导出，因此两种模式都能通过符号检查。

本插件不继承 `TagMatching`，而是自己读取 `<name>/tags`；配置列表按索引访问，映射通过 C API 遍历，写入使用导出的 `SetItem`。详细审计见 [Windows ABI](windows-abi.zh-CN.md)。

## 脚本不是沙箱代码

组件是受信任代码。quickjs-ng 的 `std` 和 `os` 已注册，脚本可以调用 `std.writeFile`、`std.popen`、`os.remove`，在 Unix 上还可以调用 `os.exec`。

真正的沙箱需要替换这些模块并限制模块解析。只给开放运行时增加零散权限检查没有意义。API 的审查重点是稳定性、正确性、生命周期和 ABI，而不是隔离不可信脚本。配置不写回磁盘也不是出于信任考虑，而是组件无法定义部署和重载语义。

## 决定公开一项能力的顺序

按下面顺序检查，第一个不满足的条件就可以否决：

| 顺序 | 问题 | 不满足时的处理 |
| --- | --- | --- |
| 1 | 四类入口是否需要它？ | 不公开 |
| 2 | 暴露的是语义还是内部表示？ | 包装语义，不公开 C++ 类型 |
| 3 | 脚本能否在组件生命周期之后持有它？ | 复制值，或发放带有效期的句柄 |
| 4 | 写入是否会绕过通知、分段或学习约束？ | 暴露操作，不暴露字段 |
| 5 | 是否依赖未导出符号或内部头文件？ | 不直接绑定，先增加适配层 |

“候选项来自表词典，选择上屏后可以学习”是要保留的语义；`Phrase`、`DictEntry`、`Spans`、`ShadowCandidate` 是不该进入脚本契约的内部表示。

新增成员的成本取决于所有权，而不取决于名称数量：

| 新增形式 | 成本 | 原因 |
| --- | --- | --- |
| 返回标量、字符串、副本或普通对象 | 低 | 不引入新类型和生命周期 |
| 脚本可以长期持有的新对象类型 | 高 | 对象形状和有效期进入契约 |
| 订阅 | 高 | 必须定义退订和销毁行为 |
| 没有所有者与失效机制的实时引用 | 不接受 | 无法防止过期访问 |

新名称必须进入接口清单测试。已有形状、生命周期和错误回退的变化需要重新评审。minor 版本不直接删除名称，需要删除时先弃用一个 minor 版本。

其他 librime 插件也采用了类似边界：内置 gear 只暴露薄接口，把 `Memory`、`TranslatorOptions`、`Poet`、`UnityTableEncoder` 的组合留在原生侧；`librime-octagram` 让计算留在原生代码，只传配置值；`librime-predict` 在处理器和翻译器之间共享引擎并使用上下文事件，对应的是共享状态和事件需求，而不是把完整 `Engine` 对象交给脚本。librime-lua 的 40 多种类型、容器实时引用和所有权转移则是本设计有意避开的做法。

## 没有采用的请求

| 请求 | 处理决定 |
| --- | --- |
| 可写的 `candidate.genuine` | 保留只读 `genuine` 和 `source`；改写使用 `candidate.with()`，避免写穿其他过滤器的输出 |
| 原始 `Memory`、`UserDb`、`LevelDb` | 使用 `dictionary`、`reverse`、`userDictionary`；原生选择学习仍需插件侧适配 |
| 通用组件工厂 | 只用 `engine.processor()` 和 `engine.translator()` 两个有明确类型的代理 |
| `Spans`、`Phrase` 对象 | 用 `candidate.syllables` 和 `composition.syllables` 返回区间副本 |
| `eval` / `load` | 计算器应解析输入，示例见 `sample/js/calculator_translator.js` |
| `collectgarbage` | 堆由 JavaScript 引擎管理 |
| 改写已经上屏的文本或确认历史 | 使用 `setStatus("selected")`、`reopenPreviousSegment()` 处理允许的场景 |
| 通用“把候选项移到第 n 位” | 各组件排序规则不同，辅助函数应放在 JavaScript 库中 |
| 通用候选删除 API | 过滤器不输出即可隐藏；真正删除属于词典操作 |
| 取消单个候选项的学习 | 需要词典层能力；当前只能从菜单隐藏 |

## 已接受的限制

- **候选项拼音。** 只能读取 `preedit` 和 `comment`。`corrector` 从注释 `［gei yu］` 提取拼音，依赖 `translator/spelling_hints`。显示模式变化时这种做法可能失效，但当前不为此暴露词典条目。
- **撤销确认。** 没有 unconfirm。`reopenPreviousSegment()` 只是重新打开 Rime 为待处理输入保留的末尾空分段；重新编辑已确认内容应使用 `segment.setStatus("selected")`。
- **分段内部的部分上屏。** 使用 `composition.syllables` 和 `input.slice`，不能只依赖分段边界。
- **学习。** `userDictionary()` 可以显式查询和更新用户词典，但不等同于当前组合的原生学习事务。需要从当前选择学习时，仍需插件侧原生 memory 适配器。
- **过滤器顺序。** 每个过滤器看到前一个过滤器的输出，不是原始词典结果。方案配置中的顺序就是处理顺序。

## 从 API v1 到 v2

- 过滤器原样输出上游候选项时保留身份，原生学习不再中断。
- 上游支持预读和继续遍历；过滤器出错时，已消费与未消费的上游都会回放。
- `{ ...candidate, comment }` 改为 `candidate.with({ comment })`，旧写法会明确报错。
- `type` 保持原义，新增 `source`。
- `store` 保存 JSON 值而非字符串，新增 `keys()`；`entries()` 返回无原型对象。`set(key, undefined)` 不再删除，删除只能调用 `delete(key)`。
- `engine.shared` 在同一引擎的组件之间共享，最后一个组件销毁时释放，对象没有原型。
- `processKey` 注入合成按键，不写入上屏历史；附带示例没有使用这个入口。
- 新增 `Context` 读取和操作、`pageDownCycle`、嵌套配置、事件、用户词典、拼写变换、文件反查以及运行时信息。
- `apiVersion` 只表示契约版本，与包版本独立，当前为 `2`。
- `create({ name })` 接收解析后的模块标识，不再是原始引用符。
- `create({ name, namespace })` 接收第二个 `@` 指定的实例别名，并将其作为配置节。
- 非法 `RIME_JS_*` 环境变量值会记录警告并忽略。

沙箱、异步处理函数、`js_formatter`、`js_grammar`、原始存储对象和跨组件事件总线仍不在范围内。

样本集共注册 57 个组件：47 个产品组件、7 个宿主限制变通组件、3 个打包或日志组件，其中 39 个可由当前 API 表达。分类和组件规范见 [移植现有组件](porting.zh-CN.md)。
