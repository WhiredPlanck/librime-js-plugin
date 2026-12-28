# 性能与内存基线

[English](benchmark.md) | 简体中文

所有组件共享一个 JavaScript 运行时。某个模块即使在单独测试时开销很小，也可能抬高整个进程的内存基线。基准测试记录加载时间、稳定运行时的延迟和常驻内存，并与仓库中的基线比较。

用例布局和进程内存辅助代码借鉴 librime-qjs。计时使用小型 `std::chrono` 工具，不引入 Google Benchmark 依赖。

## 构建

在包含 `plugins/js-plugin` 的 librime 源码树根目录运行：

```bash
cmake -S . -B build -DRIME_JS_BUILD_BENCHMARKS=ON
cmake --build build --target rime-js-benchmark
```

基准测试默认不参与普通插件构建，也不进入 `ctest`。如果已经构建插件测试对象，基准测试会复用这些对象，避免因为开启 `BUILD_TEST` 再编译一遍插件。

## 运行

每个用例在独立进程中运行。只有前一个用例的堆已经退出，常驻内存差值才有可比性。

```bash
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark \
  --check
```

加上 `--out results.json` 可以保存测量值。也可以直接运行二进制，用 `--case NAME` 指定用例，用 `--repeat N` 指定重复次数。

## 用例和指标

| 用例 | 测量内容 |
| --- | --- |
| `runtime` | 尚未加载组件时，Rime 与 JavaScript 宿主的进程总 RSS |
| `load/sort_by_pinyin` | 小型过滤器的模块加载和处理对象初始化 |
| `filter/sort_by_pinyin` | 对 100 个候选项执行一次过滤 |
| `filter/aux_lookup` | 加载 40,502 行辅助码表并执行一次查询 |
| `translator/date` | 执行一次日期翻译查询 |
| `translator/native_query` | 通过生成的 1,200 条同码表执行原生 `translator.query()`，使用默认的 1,000 条快照上限 |
| `translator/native_query_limited` | 同一查询，显式传入 `limit: 5` |
| `translator/native_query_lazy` | 通过原生 `translator.iterate()` 拉取五个候选项后跳出循环 |

每个用例报告 `load_ms`、`op_us` 和 RSS 差值。

过滤器和翻译器用例覆盖两种常见路径：遍历并改写整个菜单，以及回答一次查询。`runtime` 给出比较用的内存下限。辅助码用例检查静态表的内存表示：源文件只有约 `298 KiB`，但由 40,000 个代码数组组成的 `Map` 会超过几兆字节的 RSS 阈值。

原生查询用例检查包装内置翻译器的开销。`query()` 返回快照，因此不传 `limit` 时会在 JavaScript 看到结果前生成最多 1,000 个候选项。传入合适的 `limit` 可以提前停止；应按脚本实际使用的数量传入。普通表项和脚本翻译查询通常只返回少量候选，此时默认上限的开销很小。组件只消费前缀或循环读取候选项时，使用 `translator.iterate()`：它每次 `next()` 只拉取一个候选项，没有默认上限，关闭迭代器会释放原生翻译对象。

## 回归阈值

`benchmark/baseline.json` 保存每项指标的参考值和阈值。`--check` 在测量值超过阈值时失败。

阈值用于发现成倍增长的加载开销或菜单延迟，不是性能目标。参考值来自 Linux `RelWithDebInfo` 构建。内存阈值相对稳定；时间阈值故意留得较宽，因为具体耗时依赖机器。

- 改动降低了开销时，在同一提交中降低相应阈值。
- 改动有意接受更高开销时，提高阈值，并在提交说明中写明原因。
- 不要只为了让失败的检查通过而更新基线。

## 移动端内存

JSON 结果中的 `rss_total_mib` 是进程总内存，`rss_delta_mib` 只是该用例带来的增量。与移动平台的内存上限比较时应看前者，因为运行时和组件共用同一份进程预算。
