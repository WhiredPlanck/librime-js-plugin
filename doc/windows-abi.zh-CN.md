# Windows ABI：librime 符号限制

[English](windows-abi.md) | 简体中文

Windows 构建通常使用合并插件模式（`BUILD_MERGED_PLUGINS=ON`）。插件对象直接编入 `rime.dll`，不跨越 DLL 符号边界，因此不会出现这类链接错误。只有独立插件 DLL，或链接 `rime.lib` 的测试程序，才会碰到这条边界。

Rime 的 Windows 外部插件加载器目前还没有实现，所以 Windows 上只能使用合并构建，外部插件的能力也暂不适用。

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

`rime.dll` 只导出标记为 `RIME_DLL` 的符号，以及这些标记类的内联成员。合并构建编译插件对象时不定义 `RIME_IMPORTS`，没有 DLL 边界。独立链接的插件或测试只能使用导出的 librime 符号。

本插件的规则是：

> 不新增依赖未导出 librime 符号的接口或绑定。使用公开头文件，在 `src/compat` 中增加适配层，或先在上游导出符号。

librime 1.19.0 中与本插件相关、没有导出的符号包括：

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

这不是完整审计。重载是最容易漏掉的地方：`Config::SetString` 导出了 `const char*` 重载，却没有导出 `const string&`，实际调用哪个版本取决于实参类型。修改 librime 调用时，用下面的检查脚本核对。

上游 [rime/librime#1243](https://github.com/rime/librime/pull/1243) 处理独立构建 DLL，并标记 `Candidate`、`Segment`、`Ticket(Schema*, ...)` 构造函数和缺失的翻译类；它没有覆盖 `TagMatching`、配置读写和遍历、`ModuleManager`、`Composition`、`Menu` 及 `Schema`。

## 插件怎样避开这些限制

- 自己读取 `<name>/tags`，不继承 `TagMatching`。
- 用导出的 `SetItem` 写配置，并构造 `ConfigValue`。
- 配置列表按索引遍历，映射通过公开的 `rime_api` 迭代器遍历。
- 用已导出的 `ReverseDb` 实现 `reverse()` 和 `reverseFile()`。
- 在 `src/compat/opencc.cc` 中使用已导出的 `rime::Opencc` 方法实现 `opencc()`。
- 构造默认 `Ticket` 再填写公开字段，不调用未导出的 `Ticket(Schema*, ...)`。
- 测试通过 `rime_api` C API 注册模块。
- 把 librime 调用集中在 `src/compat`。

`Schema(const string&)` 在 1.19.0 中仍未导出，所以在当前的 1.19.0 基线中，`engine.applySchema` 只能在合并构建中工作。单独链接的 Windows 测试调用它时，可能得到运行时错误，而不是链接失败。

正式基线是 librime `1.19.0` 的合并构建。`1.19.0` 提供 `Spans::vertices()`、`ReverseDb` 导出、用户词典更新和 `Projection` 加载。librime 仍未导出 `Memory`、`UserDb`、`LevelDb` 和 `Schema`；外部插件用不了的能力会抛出普通脚本错误，不会静默回退。

## 检查 ABI 变化

C++ 构建后运行：

```bash
tools/check-windows-abi.sh <librime>/build
```

这是 PR 清单里的手动检查，不是单独的 CI 任务。

合并模式测试要编译两份对象：插件对象不能定义 `RIME_IMPORTS`，测试可执行文件导入 rime 时必须定义 `RIME_IMPORTS`。因此测试额外链接一个定义了 `RIME_IMPORTS` 的对象库（`CMakeLists.txt` 中的 `rime-js-test-objs`）。这会多编译一次插件源码，但能让 Windows 链接成立。

## 本地检查

在 Unix 上，找到 Python 3 时，`rime-js-windows-abi` 目标会检查插件对象和测试用例对象，`rime-js-gear-test` 依赖该目标。这样调用未导出的符号会直接在本地构建失败，不必等到 Windows 任务：

```console
cmake --build build --target rime-js-windows-abi
```

检查脚本把未定义的 `rime::` 引用与 `tools/windows-exports.txt` 比较，后者是从 Windows `rime.dll` 生成的导出清单。CI 使用的 librime 构建变化时，重新生成清单：

```console
tools/windows-abi-check.py --write-exports rime.dll
```

脚本还显式检查导出清单按名称无法表达的两个重载：`Ticket(Schema*, ...)` 构造函数和 `Config::SetString(path, std::string)`。唯一有意的放行项是 `Schema::Schema`：Linux 对象中包含合并构建分支，而单独链接的 Windows 测试只编译带错误处理的分支。

这是本地检查，不是完整证明。它匹配类名和方法名；如果新增了未导出、但名称与已有导出相同的重载，仍需要 Windows 任务。Windows 任务必须保持必需，不要把功能工作直接推到受保护分支。
