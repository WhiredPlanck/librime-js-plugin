# Performance and memory baseline

The components share one JavaScript runtime, so a module that is cheap on its
own can still set the process footprint for every schema. This
benchmark records load time, steady-state latency and resident memory, and
checks them against a checked-in baseline.

The case layout and the process-memory helper are borrowed from
librime-qjs. Timing is a small `std::chrono` harness rather than Google
Benchmark, so the tool builds without a new dependency; the cases do not change
if the timing loop is replaced later.

## Build

The benchmark is opt-in and is not part of the normal plugin build or `ctest`.
Run it from the librime checkout that has this plugin under
`plugins/js-plugin`:

```bash
cmake -S . -B build -DRIME_JS_BUILD_BENCHMARKS=ON
cmake --build build --target rime-js-benchmark
```

It links the plugin's test objects when they exist, so enabling `BUILD_TEST`
does not build the plugin twice.

## Run

Each case runs in its own process, because the resident-set delta is only
meaningful when the previous case's heap is gone:

```bash
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark \
  --check
```

`--out results.json` writes the measured values. The binary can also be run by
hand with `--case NAME` and `--repeat N`.

## Cases

| Case | What it measures |
| --- | --- |
| `runtime` | total RSS of rime plus the JavaScript host, before any component |
| `load/sort_by_pinyin` | module load and handler setup for a small filter |
| `filter/sort_by_pinyin` | one filter call over 100 candidates |
| `filter/aux_lookup` | load a 40,502-row aux table and run one lookup |
| `translator/date` | one date translator query |

Each case reports `load_ms`, `op_us` and the RSS delta.

## Baseline policy

`benchmark/baseline.json` holds the reference values and the budget for each
metric. `--check` fails when a value is over its budget. The budgets are
regression guards, not targets: they leave room for machine variation while
catching a handler that grows by a large factor.

When a change improves a number, lower its budget in the same commit. When a
change deliberately accepts a higher cost, raise the budget and say why in the
commit message. Do not update the baseline just to make a failing run pass.

The reference values come from a Linux `RelWithDebInfo` build. Memory budgets
are the stable part; time budgets are deliberately loose because the exact
numbers depend on the machine.

## Why these cases

The filter and translator cases cover the two common shapes: a filter that
reads and rewrites a whole menu, and a translator that answers one query. The
runtime case gives the floor both are compared with. The aux case guards the
static-table representation: its RSS budget is a few megabytes, so a `Map` of
40,000 code arrays fails even though the source file is only ~298 KiB. The
budgets catch a component that loads far more than it needs or slows the menu
by a large factor.

## Mobile ceiling

The process total (`rss_total_mib` in the JSON result) is the number to compare
with a platform limit, not `rss_delta_mib`: on mobile the runtime and the
components share one budget.
