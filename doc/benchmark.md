# Performance and memory baseline

English | [简体中文](benchmark.zh-CN.md)

All components share one JavaScript runtime. A module that is cheap on its own
can still raise the process baseline for every schema that loads it. This
benchmark records load time, steady-state latency and resident memory, and
compares them with a checked-in baseline.

The case layout and process-memory helper are borrowed from librime-qjs. Timing
uses a small `std::chrono` harness and does not depend on Google Benchmark.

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
| `filter/identity` | one pass-through `filter(translation)` call over 100 candidates |
| `filter/aux_lookup` | load a 40,502-row auxiliary table and run one lookup |
| `translator/date` | one date translator query |
| `translator/native_query` | a native `translator.query()` with the default 1000-candidate snapshot over a generated 1,200-entry table |
| `translator/native_query_limited` | the same query with an explicit `limit` of 5 |
| `translator/native_query_lazy` | a native `translator.iterate()` that pulls five candidates and breaks |

Each case reports `load_ms`, `op_us` and the RSS delta.

The filter and translator cases cover the two common paths: reading and
rewriting a whole menu, and answering one query. `filter/identity` measures
bridge overhead separately from script logic: the filter passes candidates
through without inspecting them, so the cost of wrapping them stays visible.
`runtime` gives the floor both are compared with. The auxiliary-code case
guards the static table representation: the source file is about `298 KiB`, but
a `Map` of 40,000 code arrays exceeds a several-megabyte RSS budget.

The native query cases guard the cost of wrapping a built-in translator.
`query()` returns a snapshot, so leaving its default `limit` in place
materializes up to 1,000 candidates before JavaScript sees them. Pass a `limit`
that matches what the script actually consumes to stop the work early. Ordinary
table and script queries usually return only a small menu, where the default is
cheap. When a component consumes only a prefix or loops over candidates,
`translator.iterate()` pulls one candidate per `next()` and has no default cap;
closing the iterator releases the native translation.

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

## Comparison with librime-lua

To check whether the JavaScript host has a noticeable latency or memory penalty compared with the Lua plugin, the same cases were also run against librime-lua. The comparison used librime-lua at `bebfd62` (including the GC pacing change `fdff60e`), librime 1.19.0 built as `RelWithDebInfo`, and one Linux x86_64 machine (GCC 16.2.1). The Lua plugin was built twice, against LuaJIT 2.1 and Lua 5.5.1; JavaScript uses the bundled quickjs-ng. Values are medians from seven alternating process runs with 500 operations per case. They depend on the machine and are not regression budgets.

| Case | JS (quickjs-ng) | LuaJIT 2.1 | Lua 5.5.1 |
| --- | ---: | ---: | ---: |
| `filter/identity` over 100 candidates | 60.4 µs | 93.1 µs | 62.2 µs |
| `filter/single_char` over 100 candidates | 178.6 µs | 115.6 µs | 100.5 µs |
| `filter/sort_by_pinyin` | 238.1 µs | 223.1 µs | 233.9 µs |
| `filter/aux_lookup` | 6.6 µs | 7.2 µs | 8.8 µs |
| `translator/date` | 5.4 µs | 4.8 µs | 5.3 µs |
| `translator/native_query_limited` / `_lazy` (5 candidates) | 6.8 / 7.8 µs | 15.7 / 15.8 µs | 11.1 / 10.6 µs |
| Full 1,200-candidate native query | 1123 µs | 1582 µs | 1427 µs |

The Lua plugin has no eager query-with-limit equivalent, so both Lua columns
use the lazy five-candidate path for the limited/lazy row. The
`filter/identity`, `filter/single_char`, `filter/sort_by_pinyin` and
`filter/aux_lookup` rows use equivalent modules written for this comparison;
the date row uses each plugin's sample component. `filter/identity` is also in
`benchmark/baseline.json` as a bridge-overhead guard. `filter/single_char` is
an extra comparison case and is not checked in.

| Metric | JS | LuaJIT 2.1 | Lua 5.5.1 |
| --- | ---: | ---: | ---: |
| `runtime` total RSS | 11.77 MiB | 11.67 MiB | 10.84 MiB |
| Small module load time | 0.12–0.35 ms | 0.05–0.12 ms | 0.05–0.14 ms |
| Small module RSS delta | +0.20–0.27 MiB | +0.01–0.03 MiB | +0.02–0.03 MiB |
| `filter/aux_lookup` load and first query | 53.3 ms | 33.0 ms | 32.8 ms |
| `filter/aux_lookup` RSS delta | +2.80 MiB | +6.48 MiB | +6.92 MiB |
| `filter/aux_lookup` total RSS | 14.59 MiB | 18.13 MiB | 17.67 MiB |

What the numbers show:

- JavaScript still wins when wrapping a native translator: it is about 1.3–1.4x faster than both Lua builds for the full 1,200-candidate query and about 1.4–2.3x faster for five-candidate queries. The Lua path creates a coroutine per call, wraps each candidate as userdata and runs an extra extraction call.
- Script-heavy filters now favor Lua mainly on `single_char`, where LuaJIT is about 1.5x faster than JS and Lua 5.5.1 about 1.8x faster. `sort_by_pinyin` is close on both Lua builds (within about 7%), and JS is faster on `aux_lookup` (about 1.1x faster than LuaJIT and 1.4x faster than Lua 5.5.1). On plain pass-through (`filter/identity`), JS is about 1.5x faster than LuaJIT and level with Lua 5.5.1.
- Idle RSS is close between JS and LuaJIT (11.77 versus 11.67 MiB); Lua 5.5.1 is about 1 MiB lower because its runtime library is about half the size. JS adds roughly 0.2–0.3 MiB per small component, versus almost nothing for Lua. For the large table, JS's typed arrays and packed string keep its RSS delta at 2.80 MiB against 6.48–6.92 MiB for Lua's table, making total process RSS about 3.1–3.5 MiB lower. The trade-off is a slower first load (53.3 ms versus 33 ms) because JS sorts and packs the table.
- Lua no longer takes one GC step after every translation. Its current GC pacer instead runs incremental collection during binding calls, using heap size relative to the live-object estimate. That change matters on LuaJIT: the same cases measured 115 µs for `aux_lookup`, 23.9 µs for date and 34 µs for a five-candidate native query before it, and 6.8 µs, 4.5 µs and 14.7 µs after. Comparisons against an older Lua build therefore look much worse for Lua than against the current one.
- Each host wins on a different path; neither is ahead across the board. JS now leads on native translator wrapping and `aux_lookup` and is level on `sort_by_pinyin`, while Lua still leads on `single_char`, small module loading and idle memory. Both answer the common filter and translator paths in well under a millisecond. The `native_query` guidance above is still the biggest single win on the JS side and matters more than the difference between the runtimes. Treat these numbers as a one-machine snapshot; `benchmark/baseline.json` remains the only checked-in budget.
