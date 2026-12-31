# 性能与内存基线

[English](benchmark.md) | 简体中文

所有组件共享同一个 JavaScript 运行时。某个模块单独测试时开销很小，也可能抬高所有加载它的方案的进程内存基线。基准测试记录加载时间、稳定运行时的延迟和常驻内存，并与仓库中保存的基线比较。

用例布局和进程内存测量辅助代码借鉴自 librime-qjs。计时直接使用一组小型 `std::chrono` 工具，不引入 Google Benchmark。

## 构建

在包含 `plugins/js-plugin` 的 librime 源码树根目录运行：

```bash
cmake -S . -B build -DRIME_JS_BUILD_BENCHMARKS=ON
cmake --build build --target rime-js-benchmark
```

基准测试需要显式开启，不属于普通插件构建，也不进入 `ctest`。开启 `BUILD_TEST` 时，如果插件测试对象已经存在，基准测试会直接复用，不再编译一遍插件。

## 运行

每个用例都在独立进程中运行，这样前一个用例的堆退出后，常驻内存差值才有可比性。

```bash
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark \
  --check
```

加上 `--out results.json` 可以保存测量结果。也可以直接运行二进制，用 `--case NAME` 指定用例，用 `--repeat N` 指定重复次数。

## 用例和指标

| 用例 | 测量内容 |
| --- | --- |
| `runtime` | 加载任何组件之前，Rime 与 JavaScript 宿主的总 RSS |
| `load/sort_by_pinyin` | 小型过滤器的模块加载和处理对象初始化 |
| `filter/sort_by_pinyin` | 对 100 个候选项执行一次过滤 |
| `filter/identity` | 对 100 个候选项执行一次原样透传 `filter(translation)` |
| `filter/aux_lookup` | 加载 40502 行辅助码表并执行一次查询 |
| `translator/date` | 执行一次日期翻译查询 |
| `translator/native_query` | 在生成的 1200 条同码表上调用原生 `translator.query()`，使用默认的 1000 条快照上限 |
| `translator/native_query_limited` | 同一查询，显式传入 `limit: 5` |
| `translator/native_query_lazy` | 用原生 `translator.iterate()` 拉取五个候选项后跳出循环 |

每个用例报告 `load_ms`、`op_us` 和 RSS 差值。

过滤器和翻译器用例覆盖两条常见路径：遍历并改写整个菜单，以及回答一次查询。`filter/identity` 用来测过滤器的桥接开销：它不检查候选项，从而把包装候选项的成本和脚本逻辑分开。`runtime` 给出比较用的内存下限。辅助码用例用来约束静态表的表示方式：源文件只有约 `298 KiB`，但由 4 万个代码数组组成的 `Map` 会超过几兆字节的 RSS 预算。

原生查询用例测量包装内置翻译器的开销。`query()` 返回快照，不传 `limit` 时会在 JavaScript 看到结果前生成最多 1000 个候选项。传入与脚本实际使用量相符的 `limit`，查询会提前结束。普通表项和脚本翻译查询通常只返回少量候选项，默认上限的开销很小。如果组件只消费前缀，或者本来就在循环读取候选项，应改用 `translator.iterate()`：每次 `next()` 只取一个候选项，没有默认上限，关闭迭代器就会释放原生翻译对象。

## 回归阈值

`benchmark/baseline.json` 保存每项指标的参考值和阈值。`--check` 在测量值超过阈值时失败。

阈值用于发现成倍增长的加载开销或菜单延迟，不是性能目标。参考值来自 Linux 上的 `RelWithDebInfo` 构建。内存阈值比较稳定；时间受机器影响大，阈值故意留得较宽。

- 改动降低了开销时，在同一提交中下调对应阈值。
- 改动有意接受更高开销时，上调阈值，并在提交说明中写明原因。
- 不要为了让失败的检查通过而直接更新基线。

## 移动端内存

JSON 结果中的 `rss_total_mib` 是进程总内存，`rss_delta_mib` 只是该用例带来的增量。要和移动平台的内存上限比较时应看前者，因为运行时和组件共用同一份进程预算。

## 与 librime-lua 的对比

为了看 JavaScript 宿主相比 Lua 插件是否有明显的延迟或内存劣势，也用同一组用例测了 librime-lua。环境是 librime-lua `bebfd62`（包含 GC 节奏调整 `fdff60e`）、librime 1.19.0 的 `RelWithDebInfo` 构建，以及同一台 Linux x86_64 机器（GCC 16.2.1）。Lua 分别链接 LuaJIT 2.1 和 Lua 5.5.1，JavaScript 使用内置的 quickjs-ng。下表数值是七轮交替独立进程、每个用例 500 次操作的中位数。数值受机器影响，不能当作回归阈值。

| 用例 | JS（quickjs-ng） | LuaJIT 2.1 | Lua 5.5.1 |
| --- | ---: | ---: | ---: |
| `filter/identity`，100 个候选项 | 60.4 µs | 93.1 µs | 62.2 µs |
| `filter/single_char`，100 个候选项 | 178.6 µs | 115.6 µs | 100.5 µs |
| `filter/sort_by_pinyin` | 238.1 µs | 223.1 µs | 233.9 µs |
| `filter/aux_lookup` | 6.6 µs | 7.2 µs | 8.8 µs |
| `translator/date` | 5.4 µs | 4.8 µs | 5.3 µs |
| `translator/native_query_limited` / `_lazy`，5 个候选项 | 6.8 / 7.8 µs | 15.7 / 15.8 µs | 11.1 / 10.6 µs |
| 原生查询，完整取回 1200 个候选项 | 1123 µs | 1582 µs | 1427 µs |

Lua 插件没有带 `limit` 的即时查询接口，所以 limited/lazy 这一行里，两种 Lua 构建都走惰性取 5 个候选项的路径。`filter/identity`、`filter/single_char`、`filter/sort_by_pinyin` 和 `filter/aux_lookup` 这几行使用为这次对比编写的等价模块；date 行使用两个插件各自的示例组件。`filter/identity` 也已写进 `benchmark/baseline.json`，用来保护桥接开销；`filter/single_char` 只是额外补充的对比用例，不在仓库基线中。

| 指标 | JS | LuaJIT 2.1 | Lua 5.5.1 |
| --- | ---: | ---: | ---: |
| `runtime` 总 RSS | 11.77 MiB | 11.67 MiB | 10.84 MiB |
| 小模块加载时间 | 0.12–0.35 ms | 0.05–0.12 ms | 0.05–0.14 ms |
| 小模块增加的 RSS | +0.20–0.27 MiB | +0.01–0.03 MiB | +0.02–0.03 MiB |
| `filter/aux_lookup` 加载并完成首次查询 | 53.3 ms | 33.0 ms | 32.8 ms |
| `filter/aux_lookup` RSS 增量 | +2.80 MiB | +6.48 MiB | +6.92 MiB |
| `filter/aux_lookup` 总 RSS | 14.59 MiB | 18.13 MiB | 17.67 MiB |

从数据看：

- 包装原生翻译器时，JavaScript 仍然更快：对 1200 个候选项的完整查询，JS 比两种 Lua 构建快约 1.3–1.4 倍；5 个候选项的小查询快约 1.4–2.3 倍。Lua 路径每次调用都要新建协程、把每个候选项包装成 userdata，还会多一次提取调用。
- 脚本逻辑较重的过滤器里，Lua 现在主要靠 `single_char` 领先：LuaJIT 比 JS 快约 1.5 倍，Lua 5.5.1 比 JS 快约 1.8 倍。`sort_by_pinyin` 两边已经接近，差距在约 7% 以内；`aux_lookup` 则是 JS 更快，比 LuaJIT 快约 1.1 倍，比 Lua 5.5.1 快约 1.4 倍。简单透传（`filter/identity`）方面，JS 比 LuaJIT 快约 1.5 倍，与 Lua 5.5.1 基本持平。
- JS 和 LuaJIT 的空闲 RSS 差不多，分别是 11.77 MiB 和 11.67 MiB；Lua 5.5.1 低约 1 MiB，因为它的运行时库只有约一半大小。JS 每多一个小模块约增加 0.2–0.3 MiB，Lua 几乎没有增量。对大表来说，JS 的 typed array 加打包字符串只增加 2.80 MiB，Lua table 增加 6.48–6.92 MiB，所以 JS 的进程总 RSS 低约 3.1–3.5 MiB；代价是首次加载更慢（53.3 ms 对 33 ms），因为 JS 要排序并打包这张表。
- Lua 不再在每次翻译后固定执行一步 GC，而是在绑定调用时根据堆大小和存活对象估算来推进增量回收（pacer）。这个改动对 LuaJIT 影响很大：同一批用例中，`aux_lookup` 从 115 µs 降到 6.8 µs，date 从 23.9 µs 降到 4.5 µs，5 个候选项的原生查询从 34 µs 降到 14.7 µs。拿更早的 Lua 构建来比，Lua 会显得比现在差很多。
- 两边各有快慢，没有哪一方全面占优：JS 现在在原生翻译器包装和 `aux_lookup` 上更快，`sort_by_pinyin` 基本持平；Lua 仍在 `single_char`、小模块加载和空闲内存上领先。常见过滤器和翻译器路径都在 1 ms 以内。相比宿主本身的速度差异，前面关于 `native_query` 的用法建议更值得关注，它是 JS 侧单项收益最大的地方。这些数字只是一台机器上的快照，仓库里作为阈值的仍然只有 `benchmark/baseline.json`。
