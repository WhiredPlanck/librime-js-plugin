# librime-js: extending [RIME](https://rime.im) with JavaScript

English | [简体中文](README.zh-CN.md)

![Build status](https://github.com/WhiredPlanck/librime-js-plugin/actions/workflows/ci.yml/badge.svg)

librime-js is a librime plugin that adds JavaScript component support to the RIME
input method.

It lets input schemas write candidate generation, filtering, key handling and
segmentation in JavaScript. Components use standard JavaScript patterns: ES
modules, plain objects and arrays, iterables and synchronous generators.

At the same time, they remain part of the Rime schema: dictionaries, candidate
identity, learning and configuration stay under Rime's control, and JavaScript
handles only the component's own logic.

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

## Component types and files

| Type | Handler | Purpose |
| --- | --- | --- |
| `js_translator` | `translate(input, segment)` | produce candidates |
| `js_filter` | `filter(translation)`, optional `tagsMatch(segment)` | rewrite a candidate stream lazily |
| `js_processor` | `process(key)` | handle key events |
| `js_segmentor` | `segment(segmentation)` | recognise segments |

The text after `@` is a module specifier. A bare name is resolved in the
current schema first (`<user data>/js/<schema id>/<name>.js`, then the shared
data directory), then in the flat `js/` directory (user then shared). An
explicit path such as `./name.js`, `sub/name` or `../shared/name` is resolved
from the js root without schema scope. A second `@` sets an instance alias,
which becomes the config namespace:

```yaml
- js_filter@search@radical_pinyin
```

One `rime.js` can export several components by name. Lua's leading `*` is not
supported; remove it when porting a schema. Full lookup rules are in the
[JavaScript component API](doc/js-api.md).

## Requirements

- librime `1.19.0` or newer.
- quickjs-ng `0.18.0` or newer. Linux uses the system installation by default;
  other platforms build and statically link the bundled submodule.
- ECMAScript 2026 as the language baseline. Do not rely on features
  standardised later, even if the bundled engine implements them.
- CMake `3.25` or newer.

librime `1.19.0` is the first release with `Spans::vertices()` and the
`ReverseDb` exports, so syllable and reverse-lookup APIs need no
version-specific path.

## Build and install

Link this repository into librime as `plugins/js-plugin`, then build from the
librime tree:

```bash
git clone --recurse-submodules https://github.com/WhiredPlanck/librime-js-plugin
ln -s "$(pwd)/librime-js-plugin" /path/to/librime/plugins/js-plugin
cd /path/to/librime
cmake -B build -DBUILD_MERGED_PLUGINS=OFF -DENABLE_EXTERNAL_PLUGINS=ON
cmake --build build
cmake --install build
```

librime merges plugins by default, so the external build must explicitly turn
merging off. The build output is `build/lib/rime-plugins/librime-js.so`;
installing copies it to `<libdir>/rime-plugins/`. On Unix the install also puts
`rime.d.ts` and `jsconfig.json` under `<prefix>/share/rime-js/`.

On Linux, `RIME_JS_USE_SYSTEM_QUICKJS` defaults to `ON` and looks for a system
quickjs-ng through the `qjs` CMake package or `quickjs-ng`/`qjs` pkg-config
modules. If none is found, configure fails; pass
`-DRIME_JS_USE_SYSTEM_QUICKJS=OFF` to build the bundled submodule. The system
library must include `std` and `os` modules (`quickjs-libc`).

For a merged build, use:

```bash
cmake -B build -DBUILD_MERGED_PLUGINS=ON -DENABLE_EXTERNAL_PLUGINS=OFF
```

This is the only mode on Windows, where external plugin loading is not
available. A merged build has no separate plugin file to install.

The plugin file name must match its module name: `librime-js.so` registers the
module `js`. To upgrade an external plugin, replace `librime-js.so` and restart
the input method. A leftover `librime-quickjs.so` registers a second, stale
module; remove it. Scripts under `<user data>/js/` are read at deploy time and
need no reinstall.

## Editor support

[`contrib/rime.d.ts`](contrib/rime.d.ts) and
[`contrib/jsconfig.json`](contrib/jsconfig.json) enable completion and
`checkJs` in plain JavaScript:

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

The declarations are only for editor tooling; nothing is loaded at runtime.

## Test and benchmark

Component tests run in Node without building librime:

```bash
npm test
```

C++ tests run from the librime build:

```bash
cmake -B build -DENABLE_EXTERNAL_PLUGINS=ON -DBUILD_TEST=ON
cmake --build build
ctest --test-dir build -R rime-js
```

The Node host maps `"rime"` to `test/js/rime.js`; it is a test double, not a
full engine, so a release still needs a run inside librime. With Python 3,
ctest also runs `rime-js-api-coverage` to compare `contrib/rime.d.ts` with the
binding tables. External and desktop smoke tests are described in
[Contract tests](doc/contract-tests.md).

On Unix, when Python 3 is available, the `rime-js-windows-abi` target checks
the plugin and test objects against the Windows export manifest before
`rime-js-gear-test` links; a failed check means a call would only fail in the
Windows job. See [Windows ABI](doc/windows-abi.md#the-local-guard).

Run the opt-in benchmark from the librime tree:

```bash
cmake -B build -DRIME_JS_BUILD_BENCHMARKS=ON
cmake --build build --target rime-js-benchmark
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark --check
```

See [Performance and memory baseline](doc/benchmark.md) for cases and
regression rules.

## Runtime limits

The bundled engine has no `Intl`, `Temporal`, `structuredClone` or
`AbortController`, and the host has no timer. Use `Date` and your own helpers
where needed. Handlers are synchronous: `async` functions and returned
`Promise`s are not awaited. `console` writes to Rime's log; `dispose()`,
`Symbol.dispose` and `using` work for cleanup.

## Documentation

| Document | When to read it |
| --- | --- |
| [JavaScript component API](doc/js-api.md) | Handler results, data, errors and lifetimes while writing a component |
| [Sample components](sample/README.md) | Runnable examples and their schema settings |
| [Safe JavaScript expressions](doc/expression.md) | Parsing calculator-like input with a bounded whitelist evaluator |
| [Porting existing components](doc/porting.md) | Capability checks and patterns before porting from Lua or qjs |
| [Files, static data and caches](doc/files.md) | Distributed tables, atomic replacement, binary caches and text-preserving YAML edits |
| [Design notes](doc/design.md) | Candidate identity, state, storage choices and ABI boundaries |
| [Testing without librime](doc/testing.md) | Fast component tests in Node |
| [Contract tests](doc/contract-tests.md) | Tests to add when changing behaviour or public API |
| [Naming](doc/naming.md) | Adding, renaming or deprecating API members |
| [Performance and memory baseline](doc/benchmark.md) | Load, latency and RSS regression checks |
| [Windows ABI](doc/windows-abi.md) | Windows link failures and librime symbol limits |
| [`contrib/rime.d.ts`](contrib/rime.d.ts) | Full type declarations used by editors |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | C++ source layout, bindings and release checks |
| [`AGENTS.md`](AGENTS.md) | Repository commands, boundaries and document map |

## License

The plugin core is Apache-2.0; see [`LICENSE`](LICENSE). Examples under
[`sample/js`](sample/js) are GPL-3.0-only; see
[`sample/js/LICENSE`](sample/js/LICENSE). A frontend that does not ship the
examples is unaffected. Sources and third-party components are listed in
[`THIRD_PARTY.md`](THIRD_PARTY.md); changes are recorded in
[`CHANGELOG.md`](CHANGELOG.md).
