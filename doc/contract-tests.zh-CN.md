# 契约测试

[English](contract-tests.md) | 简体中文

契约测试分三层：

- `test/contract_test.cc`：行为测试。
- `test/gear_api_test.cc`：API 清单测试。
- `test/schema_test.cc`：通过插件组合完整方案。

针对特定语料的完整移植位于仓库旁的 `lua-ports/`。本仓库用示例和中性测试覆盖同类能力，不要求插件依赖某个方案的全部文件。所有测试默认执行，没有按用例设置的开关。

## 编写行为测试

复用 `test/gear_fixture.h` 中的 `GearTest`。测试树还包含：

- `Texts()`、`Comments()`：按 `Menu` 的方式遍历候选序列。
- `CommitHistoryText()`：在未导出 `CommitHistory::repr()` 的情况下读取历史文本。
- `test/log_file.h` 中的 `NewestInfoLog()`、`ReadFile()`、`LogHas()`：检查日志。

行为测试直接驱动组件，例如在手写的 `FifoTranslation` 上调用 `filter.Apply(source, &candidates)`，或调用 `translator.Query(input, segment)`。这些测试不需要菜单、已部署词典或完整会话。

`SchemaTest` 是例外。它要验证插件与完整方案的连接方式，所以会运行真实方案。

不要使用 `rime/log_sink.h`。`SetLogSink` 只存在于 `logging-remake`，CI 针对的上游 `master` 没有这个接口。

每个测试进程使用独立数据和日志目录 `rime-js-test-env-<pid>`，因此多个二进制可以并行。日志辅助函数还按当前 PID 过滤，以应对共享日志目录。

## 行为覆盖

### 空结果、异常和候选序列

| ID | 测试 | 验证内容 |
| --- | --- | --- |
| CT-01 | `TranslatorThatDeclinesIsNotAnError` | 翻译器不产出候选项时返回 null，日志没有失败记录 |
| CT-02 | `FilterReplaysWhatTheScriptConsumed` | 过滤器输出一项后抛错，原有三个候选项仍按顺序保留 |
| CT-03 | `FilterReplaysAfterReadingAhead` | 过滤器读完上游后抛错，也能完整回放 |
| CT-03b | `ReadingOnPicksUpWhereTheLastLoopStopped` | 第二次遍历从上次停止的位置继续 |
| CT-06 | `FilterWithoutAResultLeavesTheUpstreamAlone` | 返回 `undefined` 不会清空上游 |
| CT-07 | `FilterResultThatIsNotATranslationLeavesTheUpstreamAlone` | 返回数字会记录错误并回退，不会崩溃 |
| CT-08 | `PartialTranslationKeepsWhatWasYielded` | 翻译器已经输出候选项后再抛错，已输出部分保留 |

CT-02 和 CT-03 分别覆盖“上游只读了一部分”和“上游已全部读完”。CT-08 对应翻译器的中途异常：已经交付的候选项保留，后续产出停止。

### 候选项身份与视图

| ID | 测试 | 验证内容 |
| --- | --- | --- |
| CT-04 | `FilterKeepsTheSameCandidate` | 原样输出的 `Phrase` 仍是同一个对象，满足学习判断 |
| CT-04b | `CandidateViewHasNoOwnFields` | `Object.keys` 为空；`JSON.stringify` 输出七个数据字段，不含 `source` |
| CT-04c | `SpreadCandidateIsRefused` | `{ ...candidate }` 终止本轮并报错，错误提示 `with()` |
| CT-04d | `JsonRoundTripMakesANewCandidate` | JSON 往返后是可接受的新数据，不再是原候选项 |
| CT-05 | `WithKeepsIdentityAndOverridesOnlyItsFields` | `with()` 保留身份，只覆盖传入字段 |
| CT-09 | `ViewFromAnEarlierRoundIsNotLive` | 跨调用保存的视图会抛出定义明确的错误 |
| CT-09b | `WithRefusesFieldsItCannotOwn` | `with({ start })` 抛错；空对象和 `comment` 可用 |
| CT-09c | `WithCanRelabelAndKeepsWhereItCameFrom` | 改写 `type` 后，原始类型仍能从 genuine candidate 取得 |
| CT-09d | `SourceIsTheOriginalTypeBehindARelabel` | 改写后 `type` 是新值，`source` 是旧值 |
| CT-10 | `AssigningToAViewFieldThrows` | 给视图字段赋值会抛错 |
| CT-19 | `OffsetsAreStringIndicesNotBytes`、`CandidateOffsetsAreStringIndices` | 中文输入和候选范围使用 JavaScript 字符串索引，不是 UTF-8 字节偏移 |
| CT-23b | `CandidateSyllablesComeFromTheSyllabifier`、`CandidateSyllablesSurviveAShadow`、`CompositionSyllablesUnionTheSelectedCandidates` | 音节边界来自 syllabifier，包装后仍保留；无 syllabifier 时为 `null`；组合边界取并集 |

候选视图通过 `JS_DefinePropertyGetSet` 定义不可枚举的原型字段，并安装不可枚举的 `with`、`toJSON`，最后冻结实例。因此解构和 JSON 序列化可用，展开和 `for...in` 不会复制字段。

### 配置、上下文和入口权限

| ID | 测试 | 验证内容 |
| --- | --- | --- |
| CT-11 | `ConfigValuesComeBackAsData` | 列表、映射、数字、`undefined`、`null` 递归转为普通数据 |
| CT-12 | `ContextReadsTheComposition` | `input`、`caretPos`、`segments` 描述当前组合 |
| CT-12b | `CommitHistoryIsACopy` | 按键进入上屏历史；修改返回的副本不影响原历史 |
| CT-12c | `ConfirmedPosEndsAtTheLastAcceptedSegment` | `confirmedPos` 是最后一个 selected/confirmed 分段终点 |
| CT-13b | `ConfigPathsNameAListEntryTheWayRimeDoes` | `@0` 可用于 `getString` 和 `get`，裸 `0` 可用于 `get` |
| CT-14 | `EveryContextMemberHasTheDocumentedType` | 文档中的读取、操作和配置成员均存在，返回类型正确 |
| CT-14b | `ProcessorOnlyMembersAreGated`、`ProcessorReachesEveryGatedMember` | 同一成员在翻译器中抛错、在处理器中可用；选项回调也可刷新或清理 |
| CT-16 | `SegmentViewWritesThrough` | 给 `context.segment` 添加的标签会写入实际分段 |
| CT-16b | `GetCandidateAtReadsTheMenu` | `getCandidateAt(i)` 返回指定项，越界返回 `null` |
| CT-16c | `CompositionOwnsHasFinishedComposition` | 组合谓词与分段状态一致 |
| CT-22 | `EventCallbackCanRefreshComposition`、`UpdateCallbackCannotRefreshComposition` | 选项回调可以刷新，更新回调和翻译器不能刷新 |
| CT-23 | `CompositionViewReadsTheSegmentation` | 组合视图返回空状态、分段数、末段和当前范围，不暴露修改入口 |

CT-11 的初始化通过 C++ `SetItem` 写入 `ConfigList` 和 `ConfigValue`。映射通过 C API 读取，以覆盖共享 librime 未导出 C++ 迭代器的路径。

CT-12b 通过 `Engine::ProcessKey` 添加上屏历史，而不是调用未导出的 `CommitHistory::Push`，因此也能在 Windows 和 `rime.lib` 链接模式下运行。

CT-14 用表驱动一次检查所有成员。新增成员时应更新这里。CT-14b 则必须实际调用成员，因为所有入口共享同一个 `Context` 类，仅检查对象形状无法发现权限检查缺失。

### 模块、事件和共享状态

| ID | 测试 | 验证内容 |
| --- | --- | --- |
| CT-13 | `HandleKeptPastTheComponentIsRefused` | 组件销毁后继续使用句柄会得到定义明确的错误 |
| CT-13c | `ParseKeyUsesRimeKeyNames` | 反引号与 `grave` 一致，`space` 为 `0x20`，组合键带 `ctrl`，垃圾输入为 `null` |
| CT-13d | `ParseSequenceUsesRimeSyntax` | 展开裸字符、花括号名称和组合键，拒绝错误名称 |
| CT-15 | `IdentityComesFromTheResolvedPath` | 显式和嵌套路径得到文档约定的标识，并用于配置、`type` 和 `create({ name })` |
| CT-17 | `SubscriptionsDieWithTheComponent` | 组件销毁后订阅不再触发 |
| CT-17b | `SubscriptionCallbackErrorsAreContained` | 回调异常被记录，不进入 Rime |
| CT-17c | `TranslatorCanSubscribeWhileItRuns` | 翻译过程中创建的订阅会保留并继续触发 |
| CT-18 | `EveryEventNameCanBeSubscribed` | 所有文档事件都可订阅，`on()` 返回 `off()`，未知名称抛错 |
| CT-20 | `ComponentsOfOneEngineShareState`、`SharedStateHasNoPrototype`、`SharedStateGoesAwayWithTheLastComponent`、`EnginesDoNotShareState` | 同一引擎共享无原型对象，最后组件销毁后释放，引擎之间隔离 |
| CT-21 | `StoreKeepsValuesAcrossComponents`、`StoreHandlesOpenedTogetherShareTheData` | 存储跨组件可见，删除和 JSON 值、键均保留 |
| CT-21b | `StoreRejectsValuesThatAreNotJson`、`StoreEntriesArePrototypeFree` | 函数和循环引用抛错；`entries()` 无原型，`__proto__` 按普通数据处理 |
| CT-24 | `BareNameResolvesInTheSchemaDirectory`、`SchemaScopeOutranksTheUserRoot`、`UserFileOverridesTheSharedFileAtTheSameScope` | 裸名称优先方案目录，同作用域用户文件覆盖共享文件 |
| CT-24b | `ExplicitPathCanReachAnotherSchemaDirectory`、`AliasReplacesTheDefaultConfigNamespace`、`AliasNamesTheFilterTagsSection` | 显式路径可跨方案；别名改变 `create` 和过滤器标签使用的配置节 |
| CT-24c | `LeadingStarIsNotACompatibilityPrefix` | 前导 `*` 是名称的一部分，不是 Lua 兼容前缀，也不产生警告 |

## 学习探针

Rime 的 `ProcessSegmentOnCommit` 使用下面的判断：

```cpp
auto phrase = As<Phrase>(Candidate::GetGenuineCandidate(seg.GetSelectedCandidate()));
bool recognized = Language::intelligible(phrase, this);
```

`FilterKeepsTheSameCandidate` 验证前半部分：过滤器原样输出上游 `Phrase` 后，转换仍成功，指针仍指向同一对象。重新构造 `SimpleCandidate` 会失败。

这个测试只检查身份，不写用户词典，所以不需要部署词典、`Memory` 或非空 `Language`。`FifoTranslation` 和 `GetGenuineCandidate` 带有 `RIME_DLL`，`Phrase`、`DictEntry` 为头文件内联，因此测试只依赖可链接的公开符号。

`UserDictionaryLearnsAndLooksUp` 在临时用户数据库上依次测试学习、查询、遗忘和再次查询。`ProjectionAppliesRules` 验证编译后的拼写变换。

## API 清单测试

这些测试直接读取运行时对象，检查公开名称以及不应公开的名称。

| ID | 检查内容 |
| --- | --- |
| SL-01 | `rime` 恰好导出 `Context`、`Config`、`Schema`、`Engine`、`Candidate`、`Segment`、`Composition`、`Subscription`、`Dictionary`、`Reverse`、`Store`、`UserDictionary`、`Projection`、`Processor`、`Translator`、`apiVersion`、`version`、`parseKey`、`parseSequence`、`userDataDir`、`sharedDataDir`、`userId`、`syncDir`、`distribution`、`dictionary`、`reverse`、`reverseFile`、`store`、`userDictionary`、`projection` |
| SL-02 | `Config` 不含 `save`、`load`、`saveToFile`、`loadFromFile`、`getItem`、`setItem`、`getValue`、`setValue`、`getList`、`getMap`、`setList`、`setMap` |
| SL-03 | `Engine` 不含 `activeEngine`、`compose`、`create` |
| SL-04 | `Context` 不含 `setComposition`、`segmentation`、`menu`、`memory`、`dictionary`、`userDictionary`、`getConfirmedPosition`、`getCandidate`、`hasFinishedComposition`、`confirmPreviousSelection`、notifier 访问器或 `connection` |
| SL-05 | 候选视图没有自有键和可枚举成员；原型恰好有九个字段、`with`、`toJSON`、`constructor`；对象冻结；`with()` 只接受 `text`、`comment`、`type`、`preedit`、`quality`；`source` 不序列化；不存在 `toPhrase`、`toSentence`、`getGenuine`、`getGenuineCandidates`、`append`、`toShadowCandidate`、`toUniquifiedCandidate`、`dynamicType`；`new Candidate()` 抛错 |
| SL-06 | `new Context()`、`new Config()`、`new Schema()`、`new Engine()`、`new Composition()`、`new UserDictionary()`、`new Projection()` 都抛错 |

SL-01 至 SL-04 对应 `RimeModuleExportsTypes` 和 `UndocumentedNamesAreUnreachable`；SL-05 对应 `CandidateViewHasExactlyTheDocumentedShape`；SL-06 也属于 `RimeModuleExportsTypes`。

## 真实进程冒烟测试

### 控制台

```bash
test/console-smoke.sh <build-dir>
```

脚本从临时工作目录部署方案，通过 Rime 自带的 `rime_api_console` 加载 `rime-plugins/` 中的 `librime-js`，检查真实会话里的翻译器、过滤器、处理器、按键绑定、分段器和上屏结果。

它需要 `ENABLE_EXTERNAL_PLUGINS=ON` 和 `rime_api_console`。两者都存在时，`ctest -R rime-js` 自动注册 `rime-js-console-smoke`。

控制台输入是按键序列，命名按键必须加花括号，例如 `{space}`、`{F4}`，不能只写 `space`。

### fcitx5

`test/fcitx5-smoke.py` 启动私有 fcitx5 会话，通过 fcitx5-rime 插件创建 Rime 输入上下文，选择 `rime`，再调用 `org.fcitx.Fcitx.InputContext1.ProcessKeyEvent` 输入 `date`。

测试断言 fcitx5 上屏 `date_translator.js` 生成并经过过滤器改写的日期，同时检查 fcitx5 加载的是当前构建的 `librime`。

该测试使用 D-Bus 前端，不需要显示服务器，但依赖 fcitx5、fcitx5-rime、`dbus-run-session`、Python D-Bus 和 PyGObject。依赖齐全时注册 `rime-js-fcitx5-smoke`，否则跳过。它不能替代在 GUI 应用中试用真实桌面输入法。

## 变异检查

开发测试时曾有意破坏实现，并确认相应测试失败。下表可用于复查测试是否仍在检查关键行为：

| 被人为破坏的实现 | 应失败的测试 |
| --- | --- |
| 非空脚本结果一律生成 translation | CT-01 |
| 过滤器直接返回脚本输出，不回放上游 | CT-02 |
| 只有上游为空才回放 | CT-03 |
| 所有输出都重新构造成 `SimpleCandidate` | CT-04 |
| 把候选字段定义为自有属性 | CT-04b |
| 接受没有 `text` 的普通对象 | CT-04c |
| JSON 往返仍绑定原候选项 | CT-04d |
| `with()` 返回普通数据 | CT-05 |
| 把 `undefined` 过滤结果当成空候选序列 | CT-06 |
| 允许 `with()` 覆盖 `start` | CT-09b |
| 让 `ItemToValue` 读取映射时抛错，或只转换第一层 | CT-11 |
| 上屏历史倒序或返回实时 list | CT-12b |
| 不看状态，直接返回末段终点 | CT-12c |
| 插件自行按花括号拆分按键序列 | CT-13d |
| 给 `Context` 添加 `menu`、`setComposition` 等 | CT-14 |
| 删除处理器入口检查 | CT-14b |
| 从原始引用符而不是解析路径生成标识 | CT-15 |
| 给处理函数传递分段副本 | CT-16 |
| 不读取请求索引，只返回已选候选项 | CT-16b |
| 判断组合结束时没有跳过末尾空分段 | CT-16c |
| 组件销毁后保留订阅 | CT-17 |
| 回调异常传播出信号 | CT-17b |
| 处理函数返回后禁止 `on()` | CT-17c |
| 给 `Config` 添加 `saveToFile` | SL-02 |
| 把视图字段改为可枚举，或取消冻结 | SL-05 |
| 使用 UTF-8 字节偏移 | CT-19 |
| 每个组件创建独立 `engine.shared`，或最后组件销毁后仍保留 | CT-20 |
| 跳过存储写入，或保留已删除键 | CT-21 |
| 接受函数或循环引用，或让 `entries()` 继承 `Object.prototype` | CT-21b |
| 允许翻译器或更新回调刷新组合 | CT-22 |
| 组合视图错误地返回上下文的末段 | CT-23 |

这些测试不检查精确日志文案，CT-01 只检查特定失败日志不存在；不检查真实词典内容，学习探针只验证身份；除 API 清单测试外，不固定内部 C++ 名称。

`js_formatter` 和 `js_grammar` 不在契约中，也不能意外出现在公开 API 清单里。跨组件事件总线不在范围内，也不属于契约。
