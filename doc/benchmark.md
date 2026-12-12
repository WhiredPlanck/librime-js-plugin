# Performance and memory baseline

The components share one JavaScript runtime, so a table or a module that is
cheap on its own can still set the process footprint for every schema. This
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

The two dictionary cases need the real files:

```bash
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark \
  --en2cn ecdict.txt \
  --cn2en cedict_fixed.u8 \
  --check
```

Without `--en2cn` and `--cn2en`, those two cases are skipped; the other cases
still run. `--out results.json` writes the measured values. The binary can also
be run by hand with `--case NAME` and `--repeat N`.

## Cases

| Case | What it measures |
| --- | --- |
| `runtime` | total RSS of rime plus the JavaScript host, before any component |
| `load/sort_by_pinyin` | module load and handler setup for a small filter |
| `filter/sort_by_pinyin` | one filter call over 100 candidates |
| `table/search_40k` | the `search_filter` table at 40,000 short rows |
| `filter/search_40k` | one `search_filter` call after that table is loaded |
| `table/en2cn` | the real en2cn dictionary through the same table |
| `table/cn2en` | the real cn2en dictionary through the same table |
| `translator/date` | one date translator query |

The dictionary cases flip `word<TAB>info` to `info<TAB>word` before loading, so
the prototype's key is the word and the value is the definition, which is the
shape the real filters look up.

## Baseline policy

`benchmark/baseline.json` holds the reference values and the budget for each
metric. `--check` fails when a value is over its budget. The budgets are
regression guards, not targets: they leave room for machine variation while
catching a table or a handler that grows by a large factor.

When a change improves a number, lower its budget in the same commit. When a
change deliberately accepts a higher cost, raise the budget and say why in the
commit message. Do not update the baseline just to make a failing run pass.

The reference values come from a Linux `RelWithDebInfo` build. Memory budgets
are the stable part; time budgets are deliberately loose because the exact
numbers depend on the machine.

## Why these cases

The table cases exist because the porting review found that the simple
JavaScript table costs about 14 MiB for 40,000 short rows, 28 MiB for en2cn and
80 MiB for cn2en. The first is comfortable, the second is acceptable on a
desktop, and the third is the one a memory-sensitive build should watch. The
benchmark makes that cost visible before a component is ported, instead of
after a user reports it.
