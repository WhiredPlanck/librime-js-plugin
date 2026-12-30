# Windows ABI：librime 符号限制

[English](windows-abi.md) | 简体中文

Windows 通常使用合并构建（`BUILD_MERGED_PLUGINS=ON`）。插件对象直接编入 `rime.dll`，没有 DLL 符号边界，也不会出现这类链接错误。只有独立的插件 DLL，或链接 `rime.lib` 的测试程序，才会跨越这条边界。

Rime 的 Windows 外部插件加载器目前尚不可用，因此 Windows 上只能使用合并构建，外部插件的能力也暂不适用。

## 导出规则

`rime_api.h` 只在 Windows 上定义导出宏：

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

`rime.dll` 只导出标记为 `RIME_DLL` 的符号，以及标记类的内联成员。合并构建编译插件对象时不定义 `RIME_IMPORTS`，不跨越 DLL 边界。独立链接的插件或测试只能使用导出的 librime 符号。

本插件的规则是：

> 不新增依赖未导出 librime 符号的接口或绑定。使用公开头文件，在 `src/compat` 中增加适配层，或先在上游导出符号。

librime 1.19.0 中与本插件相关且未导出的符号包括：

| 头文件或类型 | 未导出 |
| --- | --- |
| `rime/gear/filter_commons.h` | 整个 `TagMatching`（`TagMatching`、`TagsMatch`） |
| `rime/config/config_component.h` | `Config::GetItem`、`GetValue`、`SetBool`、`SetDouble`、`SetString(const string&)` |
| `rime/config/config_types.h` | `ConfigValue` 的转换和写入方法；`ConfigList::Insert`、`Resize`、`begin`、`end`；`ConfigMap::Clear`、`begin`、`end` |
| `rime/module.h` | 整个 `ModuleManager`（`instance`、`Find`、`LoadModule`） |
| `rime/menu.h` | 整个 `Menu` |
| `rime/schema.h` | `Schema::Schema()`、`Schema::Schema(const string&)` |
| `rime/composition.h` | `Composition::HasFinishedComposition`、`GetPrompt` |
| `rime/ticket.h` | `Ticket::Ticket(Schema*, const string&)` |
| `rime/dict/reverse_lookup_dictionary.h` | `ReverseLookupDictionary::Load`、`ReverseLookup`、`LookupStems` |
| `rime/commit_history.h` | `CommitHistory::Push` |
| `rime/deployer.h` | `Deployer::user_data_sync_dir()` |

这不是完整审计。重载是常见陷阱：`Config::SetString` 导出了 `const char*` 重载，却没有导出 `const string&`，实际绑定取决于实参类型。修改 librime 调用时使用下面的检查脚本。

上游 [rime/librime#1243](https://github.com/rime/librime/pull/1243) 处理独立构建 DLL，并标记 `Candidate`、`Segment`、`Ticket(Schema*, ...)` 构造函数和缺失的翻译类；它没有覆盖 `TagMatching`、配置读写和遍历、`ModuleManager`、`Composition`、`Menu` 及 `Schema`。

## 插件怎样避开这些限制

- 自己读取 `<name>/tags`，不继承 `TagMatching`。
- 用导出的 `SetItem` 写配置，并构造 `ConfigValue`。
- 配置列表按索引遍历，映射通过公开的 `rime_api` 迭代器遍历。
- 使用已导出的 `ReverseDb` 实现 `reverse()` 和 `reverseFile()`。
- 在 `src/compat/opencc.cc` 中使用已导出的 `rime::Opencc` 方法实现 `opencc()`。
- 构造默认 `Ticket` 并填写公开字段，不调用未导出的 `Ticket(Schema*, ...)`。
- 测试通过 `rime_api` C API 注册模块。
- 把 librime 调用集中在 `src/compat`。

`Schema(const string&)` 在 1.19.0 中仍未导出，因此 `engine.applySchema` 在合并构建中可用。单独链接的 Windows 测试可能在调用该操作时得到运行时错误，而不是链接失败。

正式基线是 librime `1.19.0` 的合并构建。`1.19.0` 提供 `Spans::vertices()`、`ReverseDb` 导出、用户词典更新和 `Projection` 加载。librime 仍未导出 `Memory`、`UserDb`、`LevelDb` 和 `Schema`；外部插件不可用的能力会抛出普通脚本错误。

## 检查 ABI 变化

C++ 构建后运行：

```bash
tools/check-windows-abi.sh <librime>/build
```

这是 PR 清单中的手动检查，不是独立 CI 任务。

合并模式测试需要两份编译结果：插件对象不能定义 `RIME_IMPORTS`，测试可执行文件导入 rime 时必须定义 `RIME_IMPORTS`。因此测试额外链接一个定义了 `RIME_IMPORTS` 的对象库（`CMakeLists.txt` 中的 `rime-js-test-objs`）。这多一次插件源码编译，但能让 Windows 链接成立。
