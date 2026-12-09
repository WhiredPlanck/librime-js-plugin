# librime-js：用 JavaScript 扩展 RIME

[English](README.md) | 简体中文

![构建状态](https://github.com/WhiredPlanck/librime-js-plugin/actions/workflows/ci.yml/badge.svg)

librime-js 是一款为 RIME 输入法提供 JavaScript 组件支持的 librime 插件。

它让输入方案用 JavaScript 编写候选生成、过滤、按键处理和分段逻辑。组件沿用标准 JavaScript 的写法：ES module、普通对象和数组、可迭代对象、同步生成器。

组件也仍然是 Rime 方案的一部分：词典、候选项身份、学习和配置由 Rime 管理，JavaScript 只负责组件自己的逻辑。

```js
// js/luna_pinyin/date_translator.js
import { isoDate } from "./utils/date.js";

export function create() {
    return {
        *translate(input, segment) {
            if (input !== "date") return;
            yield { text: isoDate() };
        },
    };
}
```

在方案补丁中启用：

```yaml
# *.custom.yaml
patch:
  engine/translators:
    - js_translator@date_translator
```

## 组件类型和文件

| 类型 | 处理函数 | 用途 |
| --- | --- | --- |
| `js_translator` | `translate(input, segment)` | 生成候选项 |
| `js_filter` | `filter(translation)`，可选 `tagsMatch(segment)` | 惰性改写候选序列 |
| `js_processor` | `process(key)` | 处理按键 |
| `js_segmentor` | `segment(segmentation)` | 识别分段 |

`@` 后面是模块引用符。裸名称先按方案作用域查找：先用户目录，再共享目录；找不到时再查扁平的 `js/` 目录，同样先用户后共享。`./name.js`、`sub/name`、`../shared/name` 这类显式路径从 JS 根目录解析，不带方案作用域。第二个 `@` 指定实例别名，同时作为配置命名空间：

```yaml
- js_filter@search@radical_pinyin
```

一个 `rime.js` 也可以按名称导出多个组件。Lua 名称前的 `*` 不受支持，移植时要删掉。完整查找规则见 [JavaScript 组件 API](doc/js-api.zh-CN.md)。

## 环境要求

- librime `1.19.0` 或更新版本。
- quickjs-ng `0.18.0` 或更新版本。Linux 默认使用系统安装；其他平台构建仓库内的子模块并静态链接。
- ECMAScript 2026 作为语言基线。即使内置引擎实现了更新标准中的特性，组件也不应依赖它们。
- CMake `3.25` 或更新版本。

librime `1.19.0` 首次提供 `Spans::vertices()` 和 `ReverseDb` 导出，因此音节和反查接口不需要额外的版本分支。

## 构建和安装

先把本仓库链接到 librime 的 `plugins/js-plugin`，再从 librime 源码树构建：

```bash
git clone --recurse-submodules https://github.com/WhiredPlanck/librime-js-plugin
ln -s "$(pwd)/librime-js-plugin" /path/to/librime/plugins/js-plugin
cd /path/to/librime
cmake -B build -DBUILD_MERGED_PLUGINS=OFF -DENABLE_EXTERNAL_PLUGINS=ON
cmake --build build
cmake --install build
```

librime 默认合并插件，所以独立构建必须显式关闭合并模式。构建结果是 `build/lib/rime-plugins/librime-js.so`，安装时复制到 `<libdir>/rime-plugins/`。Unix 上还会把 `rime.d.ts` 和 `jsconfig.json` 安装到 `<prefix>/share/rime-js/`。

Linux 上 `RIME_JS_USE_SYSTEM_QUICKJS` 默认为 `ON`，通过 `qjs` CMake 包或 `quickjs-ng`/`qjs` pkg-config 模块查找系统 quickjs-ng。找不到时配置会失败；传入 `-DRIME_JS_USE_SYSTEM_QUICKJS=OFF` 可改为构建仓库内子模块。系统库必须包含 `std` 和 `os` 模块（`quickjs-libc`）。

合并构建使用：

```bash
cmake -B build -DBUILD_MERGED_PLUGINS=ON -DENABLE_EXTERNAL_PLUGINS=OFF
```

Windows 只能使用这种模式，当前不能加载外部插件。合并构建没有单独的插件文件需要安装。

插件文件名必须与模块名对应：`librime-js.so` 注册模块 `js`。升级独立插件时，替换 `librime-js.so` 并重启输入法。残留的 `librime-quickjs.so` 会注册第二个旧模块，应删除。`<user data>/js/` 下的脚本在部署时读取，修改后不需要重装插件。

## 编辑器支持

[`contrib/rime.d.ts`](contrib/rime.d.ts) 和 [`contrib/jsconfig.json`](contrib/jsconfig.json) 为普通 JavaScript 提供补全和 `checkJs`：

```bash
mkdir -p "<user data>/js/type"
cp contrib/rime.d.ts "<user data>/js/type/rime.d.ts"
cp contrib/jsconfig.json "<user data>/js/jsconfig.json"
```

```js
// @ts-check
/** @param {import("rime").ComponentInfo} info */
export function create({ engine, name }) {
    const trigger = engine.schema.config.getString(`${name}/trigger`) ?? "date";
    /** @type {import("rime").TranslatorHandler} */
    return {
        *translate(input, segment) {
            if (input === trigger) yield { text: "2026-01-01" };
        },
    };
}
```

这些声明只用于编辑器，运行时不会加载。

## 测试和基准

组件测试直接在 Node 中运行，不需要构建 librime：

```bash
npm test
```

C++ 测试在 librime 构建目录中运行：

```bash
cmake -B build -DENABLE_EXTERNAL_PLUGINS=ON -DBUILD_TEST=ON
cmake --build build
ctest --test-dir build -R rime-js
```

Node 宿主把 `"rime"` 映射到 `test/js/rime.js`。它是测试替身，不是完整引擎；发布前仍需在 librime 中运行。安装 Python 3 时，ctest 还会运行 `rime-js-api-coverage`，检查 `contrib/rime.d.ts` 和绑定表是否一致。外部插件和桌面冒烟测试见 [契约测试](doc/contract-tests.zh-CN.md)。

在 Unix 上，找到 Python 3 时，`rime-js-windows-abi` 目标会在 `rime-js-gear-test` 链接前按 Windows 导出清单检查插件对象和测试对象；检查失败表示某处调用只会在 Windows 任务中失败。见 [Windows ABI](doc/windows-abi.zh-CN.md#本地检查)。

可选基准测试在 librime 源码树中运行：

```bash
cmake -B build -DRIME_JS_BUILD_BENCHMARKS=ON
cmake --build build --target rime-js-benchmark
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark --check
```

用例和回归规则见 [性能与内存基线](doc/benchmark.zh-CN.md)。

## 运行时限制

当前引擎没有 `Intl`、`Temporal`、`structuredClone` 和 `AbortController`，宿主也没有定时器。日期等处理使用 `Date` 或自己的辅助函数。处理函数必须同步，`async` 函数和返回的 `Promise` 都不会被等待。`console` 写入 Rime 日志；`dispose()`、`Symbol.dispose` 和 `using` 可用于清理。

## 文档

| 文档 | 何时阅读 |
| --- | --- |
| [JavaScript 组件 API](doc/js-api.zh-CN.md) | 编写组件时查处理函数返回值、数据、错误和生命周期 |
| [示例组件](sample/README.zh-CN.md) | 可运行示例和对应方案配置 |
| [安全的 JavaScript 表达式](doc/expression.zh-CN.md) | 用有界白名单求值器解析计算器类输入 |
| [移植现有组件](doc/porting.zh-CN.md) | 从 Lua 或 qjs 移植前核对能力和写法 |
| [文件、静态数据与缓存](doc/files.zh-CN.md) | 随方案分发的表、原子替换、二进制缓存和保留格式的 YAML 修改 |
| [设计说明](doc/design.zh-CN.md) | 候选项身份、状态、存储取舍和 ABI 边界 |
| [不构建 librime 的组件测试](doc/testing.zh-CN.md) | 在 Node 中快速测试组件 |
| [契约测试](doc/contract-tests.zh-CN.md) | 修改行为或公开 API 时需要补哪些测试 |
| [命名规则](doc/naming.zh-CN.md) | 新增、重命名或弃用 API 成员 |
| [性能与内存基线](doc/benchmark.zh-CN.md) | 加载时间、延迟和 RSS 回归检查 |
| [Windows ABI](doc/windows-abi.zh-CN.md) | Windows 链接错误和 librime 符号限制 |
| [`contrib/rime.d.ts`](contrib/rime.d.ts) | 编辑器使用的完整类型声明 |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | C++ 源码结构、绑定和发布检查 |
| [`AGENTS.md`](AGENTS.md) | 仓库命令、边界和文档地图 |

## 许可证

插件核心采用 Apache-2.0，见 [`LICENSE`](LICENSE)。[`sample/js`](sample/js) 中的示例采用 GPL-3.0-only，见 [`sample/js/LICENSE`](sample/js/LICENSE)。不分发这些示例的前端不受影响。来源和第三方组件列在 [`THIRD_PARTY.md`](THIRD_PARTY.md)，变更记录在 [`CHANGELOG.md`](CHANGELOG.md)。
