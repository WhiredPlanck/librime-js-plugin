# librime-js: extending [RIME](https://rime.im) with JavaScript

English | [简体中文](README.zh-CN.md)

![Build status](https://github.com/WhiredPlanck/librime-js-plugin/actions/workflows/ci.yml/badge.svg)

librime-js adds JavaScript translators, filters, processors and segmentors to
input schemas. A component is an ES module that receives plain data and a small
`rime` module, so scripts do not touch librime's C++ classes. The module also
provides `dictionary`, `reverse`, `userDictionary`, `projection` and `store`
for static data, reverse lookup, learning, spelling transforms and
component-local state.

Here is a date translator:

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

Enable it in a schema patch:

```yaml
# *.custom.yaml
patch:
  engine/translators:
    - js_translator@date_translator
```

## Component types

| Type | Handler | Purpose |
| --- | --- | --- |
| `js_translator` | `translate(input, segment)` | produce candidates |
| `js_filter` | `filter(translation)`, optional `tagsMatch(segment)` | read and rewrite a candidate stream lazily |
| `js_processor` | `process(key)` | handle raw key events |
| `js_segmentor` | `segment(segmentation)` | recognise segments |

The text after `@` is a module specifier. For a bare name such as
`date_translator`, the plugin looks in the current schema's directory first:
`<user data>/js/<schema id>/date_translator.js`, then the same path under the
shared data directory, then the flat `<user data>/js/date_translator.js` and
its shared counterpart.

Explicit paths such as `./name.js`, `sub/name` and `../shared/name` are
resolved from the js root and never use schema scope. A second `@` names an
instance alias, which replaces the default config namespace:

```yaml
- js_filter@search@radical_pinyin
```

A single `rime.js` can also export several components by name. Lua's leading
`*` is not a compatibility prefix; remove it when porting a schema. See the
[JavaScript component API](doc/js-api.md) for the full lookup order.

## Requirements

- librime `1.19.0` or newer. This is the source baseline for both merged and
  external-plugin builds; external plugins have the additional capability limits
  listed in [Windows ABI](doc/windows-abi.md).
- quickjs-ng 0.18.0 or newer. Linux builds use a system installation by default
  when one is found; other platforms build the bundled submodule and link it
  statically into the plugin.
- ECMAScript 2026 as the language baseline. Do not rely on features
  standardised later, even if the bundled engine implements them.
- CMake `3.25` or newer, matching librime's requirement. The plugin declares a
  lower `cmake_minimum_required` because it is only built as a subdirectory.

librime `1.19.0` is the first release with `Spans::vertices()` and the
`ReverseDb` exports, so `candidate.syllables`, `composition.syllables`,
`reverse()` and `reverseFile()` need no version-specific path.

## Building

Link this checkout as `plugins/js-plugin` inside a librime tree, then build
from the librime root:

```bash
git clone --recurse-submodules https://github.com/WhiredPlanck/librime-js-plugin
ln -s "$(pwd)/librime-js-plugin" /path/to/librime/plugins/js-plugin
cd /path/to/librime
cmake -B build -DBUILD_MERGED_PLUGINS=OFF -DENABLE_EXTERNAL_PLUGINS=ON
cmake --build build
```

librime merges plugins by default, so an external build must turn that off. The
command above produces `build/lib/rime-plugins/librime-js.so` with the
JavaScript engine inside it.

On Linux, `RIME_JS_USE_SYSTEM_QUICKJS` defaults to `ON` and looks for an
installed quickjs-ng 0.18.0 or newer through its `qjs` CMake package or the
`quickjs-ng`/`qjs` pkg-config modules. Configure with
`-DRIME_JS_USE_SYSTEM_QUICKJS=OFF` to build the bundled submodule instead; on
other systems the option defaults to `OFF`. The system build must include
quickjs-ng's `std`/`os` modules (`quickjs-libc`).

A merged build uses:

```bash
-DBUILD_MERGED_PLUGINS=ON -DENABLE_EXTERNAL_PLUGINS=OFF
```

It produces no separate plugin file; the plugin becomes part of librime. On
Windows this is the only mode, because Rime's Windows plugin loader is still a
stub and cannot load external plugin libraries. In merged mode, plugin tests
also link the plugin's objects against `rime.lib`; see
[Windows ABI](doc/windows-abi.md) for the symbol limits and workarounds.

## Installing and upgrading

```bash
cmake --install build
```

The install step copies the plugin to `<libdir>/rime-plugins/`, the directory
Rime scans at startup. On Unix it also installs `rime.d.ts` and `jsconfig.json`
under `<prefix>/share/rime-js/`. A merged build has no separate plugin file to
install.

To update an external plugin, replace the file and restart the input method.
Scripts under `<user data>/js/` are read at deploy time, so editing them does
not require reinstalling the plugin.

The plugin file name and module name must agree: `librime-js.so` registers the
module `js`. An old `librime-quickjs.so` left in the same directory registers a
second, stale module; remove it when upgrading.

## Editor completion and type checking

[`contrib/rime.d.ts`](contrib/rime.d.ts) declares the `rime` module for the
editor's TypeScript language service and `tsc --checkJs`. Components stay plain
JavaScript; no build step is required.

Copy the declarations from a source checkout:

```bash
mkdir -p "<user data>/js/type"
cp contrib/rime.d.ts "<user data>/js/type/rime.d.ts"
cp contrib/jsconfig.json "<user data>/js/jsconfig.json"
```

Open `<user data>/js/` in an editor with the TypeScript language service.
`checkJs` reports misspelled members and provides completion; nothing here is
loaded at runtime. Annotate the factory parameters and handler once to type
their arguments:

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

`// @ts-check` is optional when `checkJs` is enabled. Completion now works for
`engine.context.` and `segment.`, and removed names such as
`context.getCandidate` are reported.

## Tests

Run the C++ tests from the librime tree:

```bash
cmake -B build -DENABLE_EXTERNAL_PLUGINS=ON -DBUILD_TEST=ON
cmake --build build
ctest --test-dir build -R rime-js
```

These cover the runtime, all four component types against a real engine, and
every shipped sample.

For work on components only, use the Node test host:

```bash
npm test
```

The host maps `"rime"` to `test/js/rime.js`, so component code runs unchanged.
It is a test double, not a full engine; a release still needs a run inside
librime. See [Testing components without librime](doc/testing.md).

When Python 3 is available, ctest also registers `rime-js-api-coverage`, which
compares `contrib/rime.d.ts` with the binding tables. A build with external
plugins registers `rime-js-console-smoke`; you can also run it directly:

```bash
test/console-smoke.sh <build-dir>
```

If fcitx5, fcitx5-rime and the Python D-Bus bindings are installed, ctest
registers `rime-js-fcitx5-smoke`. It starts a private fcitx5 session, types
through D-Bus and checks the committed text. See
[Contract tests](doc/contract-tests.md) for both smoke tests.

## Benchmarks

The benchmark is opt-in:

```bash
cmake -B build -DRIME_JS_BUILD_BENCHMARKS=ON
cmake --build build --target rime-js-benchmark
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark --check
```

The cases, metrics and regression rules are in
[Performance and memory baseline](doc/benchmark.md).

## What the runtime does not have

The bundled quickjs-ng build has no `Intl`, `Temporal`, `structuredClone` or
`AbortController`, and the host provides no timer. Use `Date` and your own
helpers for date formatting, and feature-detect APIs that another host may
provide.

The host never awaits `Promise`s, so handlers cannot be `async`. `console`
writes to Rime's log. `dispose()`, `Symbol.dispose` and `using` are part of the
current language baseline and work for cleanup. Alternative APIs are listed in
the [JavaScript component API](doc/js-api.md).

## Documentation

| Document | When to read it |
| --- | --- |
| [JavaScript component API](doc/js-api.md) | Handler results, data, errors and lifetime while writing a component |
| [Sample components](sample/README.md) | Runnable examples and their schema settings |
| [Porting existing components](doc/porting.md) | Capability and limitation checks before porting from Lua or qjs |
| [Design notes](doc/design.md) | Candidate identity, state, storage choices and ABI boundaries |
| [Testing without librime](doc/testing.md) | Fast component tests in Node |
| [Contract tests](doc/contract-tests.md) | Tests to add when changing behaviour or public API |
| [Naming](doc/naming.md) | Adding, renaming or deprecating API members |
| [Performance and memory baseline](doc/benchmark.md) | Load, latency and RSS regression checks |
| [Windows ABI](doc/windows-abi.md) | librime call changes and Windows link failures |
| [`contrib/rime.d.ts`](contrib/rime.d.ts) | Full type declarations used by editors |
| [`contrib/jsconfig.json`](contrib/jsconfig.json) | Starter type-checking setup for `<user data>/js/` |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | C++ source layout, bindings and release checks |
| [`AGENTS.md`](AGENTS.md) | Repository commands, boundaries and doc map |
| [`.opencode/skills/librime-js/SKILL.md`](.opencode/skills/librime-js/SKILL.md) | Component writing, review and porting workflow |

## License

The plugin core is Apache-2.0; see [`LICENSE`](LICENSE). The example components
in [`sample/js`](sample/js) are GPL-3.0-only; see
[`sample/js/LICENSE`](sample/js/LICENSE). Several are derived from GPL-3.0
schemas. A frontend that does not ship the examples is unaffected.

Third-party components and sample sources are listed in
[`THIRD_PARTY.md`](THIRD_PARTY.md); user-visible changes are recorded in
[`CHANGELOG.md`](CHANGELOG.md).
