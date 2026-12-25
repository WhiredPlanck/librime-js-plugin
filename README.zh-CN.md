# librime-js：用 JavaScript 扩展 RIME

[English](README.md) | 简体中文

![构建状态](https://github.com/WhiredPlanck/librime-js-plugin/actions/workflows/ci.yml/badge.svg)

librime-js 让输入方案用 JavaScript 添加翻译器、过滤器、处理器和分段器。组件是 ES module，脚本通过普通数据和 `rime` 模块与引擎交互，不需要接触 librime 的 C++ 类。`dictionary`、`reverse`、`userDictionary`、`projection` 和 `store` 分别用于静态词典、反查、用户词典、拼写变换和组件状态。

下面是一个日期翻译器：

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

在方案的补丁中启用它：

```yaml
# *.custom.yaml
patch:
  engine/translators:
    - js_translator@date_translator
```

## 四类组件

| 组件类型 | 处理函数 | 用途 |
| --- | --- | --- |
| `js_translator` | `translate(input, segment)` | 生成候选项 |
| `js_filter` | `filter(translation)`，可选 `tagsMatch(segment)` | 惰性读取并改写上游候选序列 |
| `js_processor` | `process(key)` | 处理原始按键事件 |
| `js_segmentor` | `segment(segmentation)` | 识别输入分段 |

`@` 后面是模块引用符。以 `date_translator` 为例，插件先找当前方案目录中的 `<user data>/js/<schema id>/date_translator.js`，再找共享数据目录中的同名文件，之后才查找扁平的 `<user data>/js/date_translator.js` 及其共享目录版本。

`./name.js`、`sub/name`、`../shared/name` 属于显式路径，不使用方案作用域。第二个 `@` 指定实例别名，别名会取代默认的配置命名空间：

```yaml
- js_filter@search@radical_pinyin
```

一个 `rime.js` 也可以通过具名导出承载多个组件。Lua 名称前的 `*` 不是兼容前缀，移植配置时应删掉。完整查找顺序见 [JavaScript 组件 API](doc/js-api.zh-CN.md)。

## 环境要求

- librime `1.19.0` 或更新版本。合并构建和外部插件构建都以此为源码基线；外部插件另有 [Windows ABI](doc/windows-abi.zh-CN.md) 中列出的能力限制。
- quickjs-ng `0.18.0` 或更新版本。Linux 上默认使用找到的系统安装；其他平台构建仓库内的子模块并静态链接进插件。
- ECMAScript 2026。即使内置引擎实现了更新标准中的特性，组件也不应依赖这些特性。
- CMake `3.25` 或更新版本，与 librime 的要求一致。插件自己的 `cmake_minimum_required` 较低，因为它只作为子目录参与构建。

librime `1.19.0` 首次提供 `Spans::vertices()` 和 `ReverseDb` 导出，因此 `candidate.syllables`、`composition.syllables`、`reverse()` 和 `reverseFile()` 不需要按版本切换实现。

## 构建

把本仓库链接到 librime 的 `plugins/js-plugin`，然后在 librime 源码树中构建：

```bash
git clone --recurse-submodules https://github.com/WhiredPlanck/librime-js-plugin
ln -s "$(pwd)/librime-js-plugin" /path/to/librime/plugins/js-plugin
cd /path/to/librime
cmake -B build -DBUILD_MERGED_PLUGINS=OFF -DENABLE_EXTERNAL_PLUGINS=ON
cmake --build build
```

librime 默认合并插件，所以独立构建插件时要显式关闭合并模式。上述命令生成 `build/lib/rime-plugins/librime-js.so`，JavaScript 引擎已包含在文件中。

在 Linux 上，`RIME_JS_USE_SYSTEM_QUICKJS` 默认为 `ON`，会通过 `qjs` CMake 包或 `quickjs-ng`/`qjs` pkg-config 模块查找系统安装的 quickjs-ng `0.18.0` 或更新版本。加 `-DRIME_JS_USE_SYSTEM_QUICKJS=OFF` 可改为构建仓库内的子模块；其他系统上该选项默认为 `OFF`。系统版本必须包含 quickjs-ng 的 `std`/`os` 模块（`quickjs-libc`）。

合并构建使用：

```bash
-DBUILD_MERGED_PLUGINS=ON -DENABLE_EXTERNAL_PLUGINS=OFF
```

这种模式不生成独立插件文件，插件代码并入 librime。Windows 目前只能使用合并构建，因为 Rime 的 Windows 外部插件加载器尚未实现。合并模式下，插件测试还需要链接插件对象和 `rime.lib`，相关符号限制见 [Windows ABI](doc/windows-abi.zh-CN.md)。

## 安装和升级

```bash
cmake --install build
```

安装命令把插件复制到 `<libdir>/rime-plugins/`，Rime 启动时会扫描这个目录。在 Unix 上，类型声明和 `jsconfig.json` 安装到 `<prefix>/share/rime-js/`。合并构建没有单独的插件文件需要安装。

更新独立插件时，替换文件并重启输入法。`<user data>/js/` 下的脚本在部署时读取，修改脚本不需要重新安装插件。

插件文件名决定模块名：`librime-js.so` 注册模块 `js`。升级时如果目录里还留着 `librime-quickjs.so`，它会再注册一个旧模块，应将其删除。

## 编辑器补全和类型检查

[`contrib/rime.d.ts`](contrib/rime.d.ts) 声明了 `rime` 模块。编辑器中的 TypeScript 语言服务可以直接检查普通 JavaScript，不需要把组件改写成 TypeScript。

从源码检出复制配置文件：

```bash
mkdir -p "<user data>/js/type"
cp contrib/rime.d.ts "<user data>/js/type/rime.d.ts"
cp contrib/jsconfig.json "<user data>/js/jsconfig.json"
```

用编辑器打开 `<user data>/js/`。`checkJs` 会报告拼错的成员并提供补全；这些声明不会在运行时加载。只需给工厂参数和处理对象添加类型注释：

```js
// <user data>/js/date_translator.js
// @ts-check

/** @param {import("rime").ComponentInfo} info */
export function create({ engine, name }) {
    const trigger =
        engine.schema.config.getString(`${name}/trigger`) ?? "date";

    /** @type {import("rime").TranslatorHandler} */
    const handler = {
        *translate(input, segment) {
            if (input !== trigger) return;
            yield {
                text: new Date().toISOString().slice(0, 10),
                start: segment.start,
                end: segment.end,
            };
        },
    };
    return handler;
}
```

配置 `checkJs` 后，`// @ts-check` 可以省略。类型服务可以补全 `engine.context.` 和 `segment.`，也会报告已经移除的 `context.getCandidate` 等名称。

## 测试

在 librime 源码树中运行 C++ 测试：

```bash
cmake -B build -DENABLE_EXTERNAL_PLUGINS=ON -DBUILD_TEST=ON
cmake --build build
ctest --test-dir build -R rime-js
```

这些测试覆盖运行时、真实引擎中的四类组件和仓库附带的示例。

只修改组件时，可以直接使用 Node 测试宿主：

```bash
npm test
```

宿主把 `rime` 映射到 `test/js/rime.js`，组件代码无需修改。它是测试替身，不会运行完整引擎；发布前仍需在 librime 中测试。用法和限制见 [不构建 librime 的组件测试](doc/testing.zh-CN.md)。

安装 Python 3 后，ctest 还会注册 `rime-js-api-coverage`，比较 `contrib/rime.d.ts` 与绑定表中的名称。外部插件构建会注册 `rime-js-console-smoke`，也可以直接运行：

```bash
test/console-smoke.sh <build-dir>
```

如果系统装有 fcitx5、fcitx5-rime 和 Python D-Bus 绑定，ctest 会注册 `rime-js-fcitx5-smoke`。该测试启动私有 fcitx5 会话，通过 D-Bus 输入并检查上屏结果。详见 [契约测试](doc/contract-tests.zh-CN.md)。

## 基准测试

基准测试默认不构建：

```bash
cmake -B build -DRIME_JS_BUILD_BENCHMARKS=ON
cmake --build build --target rime-js-benchmark
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark --check
```

用例、指标和回归阈值见 [性能与内存基线](doc/benchmark.zh-CN.md)。

## 当前运行时缺少的功能

内置 quickjs-ng 没有 `Intl`、`Temporal`、`structuredClone` 和 `AbortController`，宿主也没有定时器。日期处理使用 `Date` 或脚本自己的辅助函数；使用可能由宿主补充的 API 前应先检测。

宿主不会等待 `Promise`，所以处理函数不能使用 `async`。`console` 写入 Rime 日志。`dispose()`、`Symbol.dispose` 和 `using` 属于当前语言基线，可用于资源清理。具体替代写法见 [JavaScript 组件 API](doc/js-api.zh-CN.md)。

## 文档入口

| 文档 | 适合什么时候读 |
| --- | --- |
| [JavaScript 组件 API](doc/js-api.zh-CN.md) | 编写组件时查询接口、返回值、错误和生命周期 |
| [示例组件](sample/README.zh-CN.md) | 查找可运行示例及其方案配置 |
| [移植现有组件](doc/porting.zh-CN.md) | 从 Lua 或 qjs 移植前判断功能与限制 |
| [设计说明](doc/design.zh-CN.md) | 了解候选项身份、状态、数据存储和 ABI 边界 |
| [组件测试](doc/testing.zh-CN.md) | 在 Node 中快速测试组件 |
| [契约测试](doc/contract-tests.zh-CN.md) | 修改插件行为或公开接口时补测试 |
| [命名规则](doc/naming.zh-CN.md) | 新增、改名或弃用 API 成员 |
| [性能与内存基线](doc/benchmark.zh-CN.md) | 运行性能回归检查 |
| [Windows ABI](doc/windows-abi.zh-CN.md) | 修改 librime 调用或处理 Windows 链接问题 |
| [`contrib/rime.d.ts`](contrib/rime.d.ts) | 查询编辑器使用的完整类型声明 |
| [`contrib/jsconfig.json`](contrib/jsconfig.json) | 配置 `<user data>/js/` 下的类型检查 |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | 修改 C++ 源码、绑定和发布流程 |
| [`AGENTS.md`](AGENTS.md) | 查看仓库命令、修改边界和文档索引 |

## 许可证

插件核心采用 Apache-2.0，见 [`LICENSE`](LICENSE)。[`sample/js`](sample/js) 中的示例采用 GPL-3.0-only，因为其中一些派生自同许可证的输入方案。不分发这些示例的前端不受示例许可证影响。

第三方组件及示例来源列在 [`THIRD_PARTY.md`](THIRD_PARTY.md)，用户可见变更记录在 [`CHANGELOG.md`](CHANGELOG.md)。
