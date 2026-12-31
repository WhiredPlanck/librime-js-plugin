# 契约测试

[English](contract-tests.md) | 简体中文

契约测试覆盖插件行为、公开名称和真实进程冒烟路径，默认全部执行：

```bash
ctest --test-dir build -R rime-js
```

## 测试文件

- `test/contract_test.cc`：处理函数、候选项、配置、上下文、事件、生命周期和模块加载的行为测试。
- `test/gear_api_test.cc`：检查 `rime` 的公开接口和不得出现的名称。它还覆盖 `componentData` 类型和工厂、词典词条元数据与短语构造、解码和候选项元数据，以及 `userDictionary().candidate()` 的字段校验、原生短语生成和学习/删除。
- `test/schema_test.cc`：通过插件组合完整方案。
- `test/js/`：Node 测试宿主和示例测试，单独用 `npm test` 运行，见 [不构建 librime 的组件测试](testing.zh-CN.md)。

这里的测试和示例保持中性，不把某个方案的文件或数据带进仓库。特定方案的完整移植不属于本仓库。

## 添加行为测试

复用 `test/gear_fixture.h` 中的 `GearTest`。`Texts()`、`Comments()`、`CommitHistoryText()` 和 `test/log_file.h` 里的日志辅助函数可以简化断言。

多数测试直接在手写输出上驱动单个组件：

- 过滤器：`filter.Apply(source, &candidates)`；
- 翻译器：`translator.Query(input, segment)`。

它们不需要部署词典或完整会话。只有测试插件接线或完整方案时才使用 `SchemaTest`。

每个测试进程使用独立的数据和日志目录（`rime-js-test-env-<pid>`），多个测试二进制可以并行。不要使用 `rime/log_sink.h`：上游 `master` 没有 `SetLogSink`。

修改行为时，按需要覆盖以下公开约定：

- 翻译器、过滤器和分段器的返回值与异常回退；
- 原生翻译器查询快照、惰性迭代、上限和清理；
- 原生候选项 `queryRange` 的查询坐标、保留规则和无法表示时的回退；
- 惰性候选流、预读、回放和清理；
- 候选项身份、`with()` 字段与范围覆盖、视图有效期和普通数据；
- 候选项 `kind`/`phrase` 元数据、shadow/genuine 继承和 `toJSON()` 排除；
- 词典词条的 `spellings`/`commitCount`，`dictionary().decode()` 以及 `dictionary().candidate()` 的字段校验、语言解析、元数据和原生短语生成；
- 可学习候选项的字段、`weight`/`commitCount`、原生短语生成，以及用户词典学习和删除；
- 配置路径、列表索引和类型转换；
- 上下文读取、组合操作、空输入占位分段请求和入口权限；
- 事件订阅、异常和销毁；
- 模块解析、别名、模块标识和配置命名空间；
- `engine.shared`、`store`、`componentData`，以及文件、路径和 UTF-8 校验；
- JavaScript 字符串索引、音节边界和句柄生命周期。

测试应断言公开行为，不固定日志文案。学习身份检查使用 `Candidate::GetGenuineCandidate`：原样输出的上游 `Phrase` 必须还是同一个对象。这项检查不需要真实词典或用户词典写入。

## 接口清单测试

`test/gear_api_test.cc` 在运行时读取模块，检查导出列表和禁止出现的名称。给 `Config` 增加 `saveToFile`、增加通用构造函数，暴露 `Menu`、`Context.setComposition`，或公开 `remainingCodeLength` 等评分内部字段，都应让测试失败。

新增 API 成员时，同时更新 [API 文档](js-api.zh-CN.md)、`contrib/rime.d.ts`、绑定表和接口清单测试。

## 冒烟测试

控制台冒烟测试需要开启 `ENABLE_EXTERNAL_PLUGINS=ON`，并提供 `rime_api_console`。它在临时目录部署方案，通过 `rime_api_console` 加载插件，检查真实会话中的翻译器、过滤器、处理器、按键绑定、分段器和上屏结果：

```bash
test/console-smoke.sh <build-dir>
```

两个条件都满足时，ctest 会自动注册 `rime-js-console-smoke`。控制台输入是按键序列，命名键要加花括号：写 `{space}`、`{F4}`，不要写成 `space`。

安装 `fcitx5`、`fcitx5-rime`、`dbus-run-session`、Python D-Bus 和 PyGObject 后，ctest 还会注册 `rime-js-fcitx5-smoke`。测试启动私有 fcitx5 会话，通过 D-Bus 输入，检查 `date_translator.js` 生成、经过过滤器改写的日期能否上屏。它不需要显示服务器；缺少依赖时跳过。它不能替代在 GUI 应用中试用桌面输入法。

测试宿主的能力和限制见 [不构建 librime 的组件测试](testing.zh-CN.md)。

## 不在这些测试中的内容

- 精确日志文案；只要求正常拒绝翻译的组件不记录错误日志。
- 生产词典或用户词典内容；测试使用临时夹具和数据库。
- 接口清单测试之外的内部 C++ 名称。
- `js_formatter` 和 `js_grammar`；它们不属于契约。
- 跨组件事件总线；不在范围内。
