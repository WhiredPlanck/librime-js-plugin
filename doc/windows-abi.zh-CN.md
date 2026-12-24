# Windows ABI：插件不能链接哪些符号

[English](windows-abi.md) | 简体中文

Windows 的合并构建不会遇到本文的大部分链接问题。只有插件对象需要链接 `rime.lib` 时，例如独立测试程序或独立插件 DLL，DLL 导出边界才会出现。

本文的实测基线是 librime `1.18.0`、MSVC `14.52` 和 MinGW-w64 `16.2`，并补充了 librime `1.19.0` 的变化。文中列为未导出的类在 `1.19.0` 中仍未导出。审计发现尚未整理成上游问题报告。

## DLL 导出边界

`rime_api.h` 只在 Windows 定义导出宏：

```c
#if defined(_WIN32)
#if defined(RIME_EXPORTS)      /* building rime.dll */
#define RIME_DLL __declspec(dllexport)
#elif defined(RIME_IMPORTS)    /* using rime.dll  */
#define RIME_DLL __declspec(dllimport)
#else                          /* static         */
#define RIME_DLL
#endif
#else
#define RIME_DLL
#endif
```

因此：

- `rime.dll` 只导出标记 `RIME_DLL` 的符号，以及标记类的内联成员。
- 合并构建使用 `BUILD_MERGED_PLUGINS=ON`，插件对象直接进入 `rime.dll`，此时 `RIME_DLL` 为空，不存在跨 DLL 链接。
- 插件对象单独链接 `rime.lib` 时，所有未导出的外部符号都会成为链接问题。

上游 PR [#1243](https://github.com/rime/librime/pull/1243) 涉及独立 DLL。文档记录时，该 PR 仍处于 open、changes requested 状态。Windows 插件加载器在 `plugins/plugins_module.cc` 中仍返回空路径，因此当前 Windows 无法加载外部插件。

ABI 审计和本地检查脚本已经完成，但 ABI guard 目前仍是手动检查及 PR 清单项，没有独立 CI job 自动执行。它与“Windows 外部插件尚被上游加载器阻塞”是两件事。

## 实测的链接失败

`rime-js-gear-test.exe` 链接插件对象和 `rime.lib`，以便在真实引擎中驱动组件。MSVC 和 MinGW-w64 都报告以下 8 个缺失符号：

| 符号 | 声明位置 |
| --- | --- |
| `rime::TagMatching::TagMatching(const Ticket&)` | `rime/gear/filter_commons.h` |
| `rime::TagMatching::TagsMatch(Segment*)` | `rime/gear/filter_commons.h` |
| `rime::Config::SetBool(const string&, bool)` | `rime/config/config_component.h` |
| `rime::Config::SetDouble(const string&, double)` | `rime/config/config_component.h` |
| `rime::Config::SetString(const string&, const string&)` | `rime/config/config_component.h` |
| `rime::ModuleManager::instance()` | `rime/module.h` |
| `rime::ModuleManager::Find(const string&)` | `rime/module.h` |
| `rime::ModuleManager::LoadModule(RimeModule*)` | `rime/module.h` |

绕过这些符号后，链接错误变成重复定义：

```text
rime.lib(rime.dll) : error LNK2005: rime::Candidate::Candidate(...) already defined in candidate_spec.cc.obj
rime.lib(rime.dll) : error LNK2005: rime::Candidate::~Candidate(void) already defined in candidate_spec.cc.obj
rime.lib(rime.dll) : error LNK2005: rime::Translation::exhausted(void) const already defined in js_translation.cc.obj
```

插件对象编译时 `RIME_DLL` 为空，于是标记类中的内联成员也在插件对象里生成了一份定义；同一成员同时又由 `rime.dll` 导出。

## 独立链接时可能遇到的其他缺口

librime-lua 也继承 `TagMatching`，并使用相同的配置 setter，所以独立链接时会遇到同一批符号。它没有暴露这些问题，是因为 Windows 使用合并构建，也没有单独链接插件对象的测试程序；其他平台上的 `RIME_DLL` 为空，不会隐藏符号。

对 Release 合并构建中 `rime-lua-objs` 的未定义 librime 符号进行检查，再对照头文件，可以得到以下列表：

| 头文件 | 未导出成员 |
| --- | --- |
| `rime/gear/filter_commons.h` | 整个 `TagMatching` |
| `rime/config/config_component.h` | `Config::GetItem`、`GetValue`、`SetBool`、`SetDouble`、`SetString(const string&, const string&)` |
| `rime/config/config_types.h` | `ConfigValue::GetBool`、`GetDouble`、`SetBool`、`SetInt`、`SetDouble`、`SetString` 的两个重载；`ConfigList::Insert`、`Resize`、`begin`、`end`；`ConfigMap::Clear`、`begin`、`end` |
| `rime/composition.h` | `Composition::HasFinishedComposition`、`GetPrompt` |
| `rime/menu.h` | 整个 `Menu` |
| `rime/schema.h` | `Schema::Schema()`、`Schema::Schema(const string&)` |
| `rime/deployer.h` | `Deployer::user_data_sync_dir()` |
| `rime/dict/reverse_lookup_dictionary.h` | `ReverseLookupDictionary::Load/ReverseLookup/LookupStems` |
| `rime/ticket.h` | `Ticket::Ticket(Schema*, const string&)` |
| `rime/commit_history.h` | `CommitHistory::Push` |
| `rime/module.h` | 整个 `ModuleManager` |

这些声明没有 `RIME_DLL`，定义又在类外，因此符号不在 DLL 中。列表不是完整审计：仅靠注释和符号匹配无法可靠区分所有重载。

例如，`Config::SetString` 的 `const char*` 重载已导出，`const string&` 重载未导出。调用参数类型一变，链接结果也会变。第一轮审计还曾因此漏掉 `ConfigValue::SetInt`、`ConfigValue::SetString` 和 `ConfigMap::Clear`。

`Memory`、`Poet`、`Spans`、`Switcher`、`TableTranslator`、`UnityTableEncoder`、`ScriptTranslator`、`ReverseLookupDictionary`、`CommitHistory` 和 `Segment` 自有方法等更深层内部类型也有类似问题。#1243 覆盖了 `Segment` 和多数 `translation.h` 类。

`Spans` 的当前用法是例外：`Phrase::spans()` 和 `Spans::vertices()` 为头文件内联，`Candidate::GetGenuineCandidate` 已导出，所以 `compat/spans.cc` 不需要新增导出。

## #1243 没有覆盖的部分

#1243 为 `Candidate`、`Segment`、`Ticket(Schema*, ...)` 和缺少的 `Translation` 子类等补充导出，并通过插件目录的 `COMPILE_DEFINITIONS` 给独立插件添加 `RIME_IMPORTS`。

它没有处理：

- `rime/gear/filter_commons.h` 中的 `TagMatching`。
- `rime/config/config_component.h`、`config_types.h` 中的 setter 和迭代。
- `rime/module.h` 中的 `ModuleManager`。
- `rime/composition.h`、`rime/menu.h`、`rime/schema.h`。

这些就是当前插件需要绕开的缺口。

上游需要补齐的不是一套新 ABI，而是给现有导出集中遗漏的辅助接口补标 `RIME_DLL`：`TagMatching`、 `Config` 和 `ConfigValue` 的访问器与 setter、`ConfigList`/`ConfigMap` 迭代，以及 `ModuleManager`。目前 `Config::SetInt` 已导出，`SetBool`、`SetDouble` 和 `SetString(const string&)` 没有；`ConfigValue` 导出 `GetInt`/`GetString`，却不导出 `GetBool`/`GetDouble` 和任何 setter。`ConfigList`、`ConfigMap` 的元素访问已导出，但 range-for 所需的 `begin()`/`end()` 没有。

## 当前插件的替代实现

- `reverse(name)` 直接打开 `staging_dir/<name>.reverse.bin` 对应的 `ReverseDb`，找不到时回退到 `prebuilt_data_dir`。`ReverseDb` 的构造函数、`Load` 和 `Lookup` 已导出，`ReverseLookupDictionary` 则没有。
- `reverseFile` 同样使用 `ReverseDb` 打开随方案分发的文件，不增加符号要求。
- `syncDir` 由公开的 `sync_dir / user_id` 字段组成。
- 私有词典创建默认 `Ticket`，再填写公开字段，不调用未导出的 `Ticket(Schema*, ...)`。
- `applySchema` 需要未导出的 `Schema(const string&)`。合并 Windows 插件没有定义 `RIME_IMPORTS`，可以使用；单独链接的 Windows 测试会收到明确的运行时错误，而不是链接失败。
- 示例测试通过继承的 `list::push_back` 记录历史，不调用 `CommitHistory::Push`。

其余规避方式包括：

- 自己读取 `<name>/tags`，不继承 `TagMatching`。
- 构造 `ConfigValue`，通过导出的 `SetItem` 写配置。
- 按索引遍历 `ConfigList`，不使用 range-for。
- 从公开 list 构造上屏历史文本，不调用未导出的 `CommitHistory::repr()`。
- 用导出的 `config_begin_map`、`config_next`、`config_end` 遍历 `ConfigMap`。
- 测试中通过 `rime_api` C API 设置模块，不使用 `ModuleManager`。

## 合并模式测试为什么要编译两遍

合并构建中的测试是第三种配置：

- 插件对象属于 `rime.dll`，编译时不能定义 `RIME_IMPORTS`。
- 测试是独立可执行文件，需要导入 rime，编译时必须定义 `RIME_IMPORTS`。

同一份对象不能同时满足两种定义。因此 `CMakeLists.txt` 为测试再建一个定义了 `RIME_IMPORTS` 的对象库 `rime-js-test-objs`。代价是插件源码多编译一遍，收益是 Windows 测试可以正确链接。

## librime 1.19.0 基线

插件把 librime 调用集中在 `src/compat`。所有平台和两种构建模式的最低源码版本都是 librime `1.19.0`。

`1.19.0` 首次提供 `Spans::vertices()` 和 `ReverseDb` 导出，因此：

- `candidate.syllables`、`composition.syllables` 不需要版本分支。
- `reverse()`、`reverseFile()` 不需要额外导出请求。
- `ReverseDb` 的构造函数、`Load`、`Lookup` 可供外部插件使用；`1.18.0` 尚未导出。
- `UserDictionary::LookupWords/UpdateEntry/Reload` 和 `Projection::Load/Apply` 已导出，可以使用用户词典和拼写变换。
- 组件工厂通过虚函数 `Create(Ticket)` 和小型私有 schema 调用，不使用未导出的 `Create(string, ...)` 重载。

`Schema` 仍未导出，所以 `engine.applySchema` 依赖合并构建，或更新版本的外部构建。`ReverseLookupDictionary`、`Memory`、`UserDb`、`LevelDb` 成员仍未导出，在外部插件中保持可选或不可用。

`dictionary`、`reverse`、`userDictionary` 的句柄绑定到打开它们的组件。组件销毁后，继续使用句柄会得到明确的生命周期错误。某项能力不可用时也会抛出普通脚本错误，不会静默退回另一种行为。
