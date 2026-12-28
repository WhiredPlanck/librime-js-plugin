# Performance and memory baseline

English | [简体中文](benchmark.zh-CN.md)

All components share one JavaScript runtime. A module that is cheap on its own
can still raise the process baseline for every schema that loads it. This
benchmark records load time, steady-state latency and resident memory, and
compares them with a checked-in baseline.

The case layout and process-memory helper are borrowed from librime-qjs.
Timing uses a small `std::chrono` harness rather than Google Benchmark, so the
tool adds no dependency.

## Build

Run from a librime checkout with this plugin under `plugins/js-plugin`:

```bash
cmake -S . -B build -DRIME_JS_BUILD_BENCHMARKS=ON
cmake --build build --target rime-js-benchmark
```

The benchmark is opt-in and is not part of the normal plugin build or `ctest`.
If plugin test objects already exist, it reuses them instead of compiling the
plugin a second time when `BUILD_TEST` is enabled.

## Run

Each case runs in its own process. The resident-set delta is only meaningful
when the previous case's heap has exited.

```bash
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark \
  --check
```

`--out results.json` saves the measurements. You can also run the binary
directly with `--case NAME` and `--repeat N`.

## Cases and metrics

| Case | What it measures |
| --- | --- |
| `runtime` | total RSS of Rime and the JavaScript host before any component |
| `load/sort_by_pinyin` | module load and handler setup for a small filter |
| `filter/sort_by_pinyin` | one filter call over 100 candidates |
| `filter/aux_lookup` | load a 40,502-row auxiliary table and run one lookup |
| `translator/date` | one date translator query |
| `translator/native_query` | a native `translator.query()` with the default 1000-candidate snapshot over a generated 1,200-entry table |
| `translator/native_query_limited` | the same query with an explicit `limit` of 5 |
| `translator/native_query_lazy` | a native `translator.iterate()` that pulls five candidates and breaks |

Each case reports `load_ms`, `op_us` and the RSS delta.

The filter and translator cases cover the two common paths: reading and
rewriting a whole menu, and answering one query. `runtime` gives the floor both
are compared with. The auxiliary-code case guards the static table
representation: the source file is about `298 KiB`, but a `Map` of 40,000 code
arrays exceeds a several-megabyte RSS budget.

The native query cases guard the cost of wrapping a built-in translator.
`query()` returns a snapshot, so leaving its default `limit` in place
materializes up to 1,000 candidates before JavaScript sees them. Passing a
limit stops that work early; pass one that matches what the script actually
consumes. Ordinary table and script queries usually return only a small menu,
where the default is cheap. When a component consumes only a prefix or loops
over candidates, `translator.iterate()` pulls one candidate per `next()` and
has no default cap; closing the iterator releases the native translation.

## Regression budgets

`benchmark/baseline.json` contains the reference values and a budget for each
metric. `--check` fails when a value exceeds its budget.

Budgets are regression guards, not performance targets. They leave room for
machine variation while catching a handler that grows by a large factor. The
reference values come from a Linux `RelWithDebInfo` build. Memory budgets are
the stable part; time budgets are deliberately loose because exact timings
depend on the machine.

- When a change improves a number, lower its budget in the same commit.
- When a change deliberately accepts a higher cost, raise the budget and say
  why in the commit message.
- Do not update the baseline just to make a failing run pass.

## Mobile memory

`rss_total_mib` in the JSON result is the process total; `rss_delta_mib` is only
the case's increment. Compare `rss_total_mib` with a platform memory limit,
because the runtime and components share one budget on mobile.
