# 命名规则

[English](naming.md) | 简体中文

[JavaScript 组件 API](js-api.zh-CN.md) 定义公开接口，[设计说明](design.zh-CN.md) 说明哪些能力应当公开。本文约定这些能力的名称。

插件目前仍在 1.0 之前。API v2 随 0.4.0 发布；1.0 之前发现命名不合适可以直接改，1.0 之后则要先保留一个弃用版本。

## 三条规则

1. **概念与 rime 一致时，沿用原名称并改成 camelCase。**
   `Context::Commit()` 对应 `commit()`，`Schema::schema_id()` 对应 `schemaId`。

2. **值用属性，操作用方法，谓词带 `is` 或 `has`。**
   `input()` 和 `caret_pos()` 变成 `input` 和 `caretPos`；`Commit()` 仍是 `commit()`。需要构造并返回对象的读取保留 `get`，例如 `getPreedit()`。谓词用 `isComposing()`、`hasMenu()`。

3. **语义不同、签名不同，或属于宿主封装时，另起名称并记录映射。**
   这里要暴露的是静态词典查询，不照搬 `Memory` 这个名字，所以用 `dictionary()`。`ConfigItem` 节点同样不暴露，配置值通过 `config.get()` 读取。类型声明的注释要写出对应的 rime 概念；没有对应概念时写 `not in rime`。

新名称仍应尽量短，直接说明用途，例如 `with`、`source`、`genuine`、`store`、`parseKey`。

## 一个概念只用一个名字

同一个值不能有两个名字。例外只有两种：

- 兼容旧接口：标记 `@deprecated`，并在下一个 minor 版本删除。
- 语义确实不同：`context.segment` 是当前调用中的分段，`context.composition.back` 是最后一个分段。

`context.segments` 和 `composition.segments` 返回内容相同的分段视图数组。前者是短路径，后者属于组合视图，不算重复命名。

## 与 rime 的对照

| 概念 | rime 中的名称 | JavaScript 接口 |
| --- | --- | --- |
| 输入、光标 | `Context::input()`、`caret_pos()` | `context.input`、`caretPos` |
| 已确认前缀 | `Segmentation::GetConfirmedPosition()` | `context.confirmedPos` |
| 当前分段 | 调用期间的 `Composition::back()` | `context.segment` |
| 指定位置的候选项 | `Segment::GetCandidateAt()` | `segment.getCandidateAt(i)` |
| 组合是否结束 | `Composition::HasFinishedComposition()` | `composition.hasFinishedComposition()` |
| 改写候选项 | 没有对应的 setter | `candidate.with({...})` |
| 来源类型 | shadow / genuine type | `candidate.source` |
| 原始候选项 | `Candidate::GetGenuineCandidate()` | `candidate.genuine` |
| 原生查询区间 | rime 中没有对应成员 | `candidate.queryRange` |
| 原生候选项类别 | `Sentence`、`Phrase`、`SimpleCandidate`、`ShadowCandidate`、`UniquifiedCandidate` | `candidate.kind` |
| 短语元数据 | `Phrase::language()`、`Phrase::weight()`、`DictEntry::commit_count` | `candidate.phrase` |
| 短语音节编码 | `Dictionary::Decode(Phrase::code())` | `dictionary().decode(candidate)` |
| 静态词典、反查 | `Memory`、`ReverseDb` | `rime.dictionary()`、`rime.reverse()` |
| 用户词典 | `UserDictionary` over `UserDb` | `rime.userDictionary()` |
| 可学习候选项 | 带 `Language` 的 `Phrase` | `userDictionary().candidate(spec)` |
| 词典短语候选项 | 带 `Language` 的 `Phrase` | `dictionary().candidate(spec)` |
| 组件存储 | rime 中没有对应概念 | `rime.store()` |
| 组件数据目录 | rime 中没有对应概念 | `rime.componentData()` |
| 已部署方案或配置快照 | `Config::Require("schema"/"config")` 配置树 | `rime.schema(id)` |
| YAML 配置文件 | `Config::LoadFromFile()`、`Config::SaveToFile()` | `rime.configFile(file)`、`ConfigFile.save()` |
| 安装标识 | `installation.yaml` 的 `installation_id` | `rime.getInstallationId()` |
| 拼写变换 | `Projection` | `rime.projection()` |
| OpenCC 转换器 | `Opencc` | `rime.opencc()` |
| 事件 | `commit_notifier().connect()` | `context.on("commit")` |
| 空输入候选 | rime 中没有对应概念（空输入时没有分段） | `context.showOnEmpty(tags)` |
| 按键解析 | `KeyEvent::Parse()`、`KeySequence::Parse()` | `parseKey()`、`parseSequence()` |
| 切换方案 | `Engine::ApplySchema(Schema*)` | `engine.applySchema(id)` |
| 方案标识 | `Schema::schema_id()` | `schema.schemaId` |
| 预编辑、候选预览 | `Context::GetPreedit()`、`GetCandidatePreview()` | `getPreedit()`、`getCandidatePreview()` |

上屏、输入编辑、选项和分段字段也沿用 rime 的名称，改成 camelCase，例如 `commit`、`pushInput`、`getOption`、`segment.status`。

`store` 和 `componentData` 都不能当作 `LevelDb` 的改名。`LevelDb` 是 `UserDb` 根据 `db_class` 选择的后端，带有用户词典元数据和事务，而且没有导出。脚本通过 `userDictionary()` 使用用户词典，通过 `store()` 保存组件自己的 JSON 状态。`componentData` 是组件自己的文件目录，按方案或用户隔离，rime 中没有对应概念；名称描述的是“组件私有数据文件”这项能力，与数据库实现无关。

`dictionary` 和 `reverse` 对应静态数据：只读、随方案分发、所有用户共享。`userDictionary` 保存学习结果，`store` 和 `componentData` 保存组件自己的状态。`schema(id)` 沿用 rime 的方案概念，但返回独立快照；以 `.` 开头的标识读取 `.default` 等顶层配置。`configFile(file)` 表示文件配置能力：`ConfigFile` 继承 `Config`，再增加显式的 `save()`。`getInstallationId()` 用函数而不是属性，因为每次调用都会重新读取 `installation.yaml`，部署前还可能返回 `null`；`userId` 仍是 deployer 的启动快照。

## 宿主新增的概念

- `context.segment` 是当前调用中的分段，不一定是最后一个分段。
- `candidate.with()` 用来改写候选项，同时保留身份。
- `engine.shared`、`engine.processor()`、`engine.translator()` 是宿主设施，没有对应的 C++ 成员。
- `userDictionary().candidate(spec)` 和 `dictionary().candidate(spec)` 构造原生短语，但不暴露 `Phrase`、`Language` 或 `DictEntry`。
- `candidate.kind`、`candidate.phrase` 和 `dictionary().decode(candidate)` 是只读元数据视图或副本，不是 librime 对象或句柄。
- `schema(id)` 是快照工厂，不是活的 `Schema` 句柄；`configFile()` 返回由句柄持有的配置文档，`save()` 必须显式调用。
- `context.on()` 返回 `Subscription`，rime 返回的是 signals2 connection。
- `context.showOnEmpty()` 只能在提交回调中调用，用来请求在下一次空输入更新时插入零长度占位分段；rime 中没有对应操作。

## 类型声明和覆盖检查

`contrib/rime.d.ts` 声明 `apiVersion` 2 的接口。成员注释要写出对应的 rime 概念；弃用名称添加一行 `@deprecated`。

`tools/check-api-coverage.py` 会比较类型声明和绑定表，也可以直接运行：

```bash
ctest -R rime-js-api-coverage
```

名称只出现在其中一侧时测试失败。新增名称还要同步修改 `doc/js-api.md` 和 `test/gear_api_test.cc`，不能只改绑定。
