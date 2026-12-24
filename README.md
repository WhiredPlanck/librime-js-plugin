# librime-js: extending [RIME](https://rime.im) with JavaScript

![Build status](https://github.com/WhiredPlanck/librime-js-plugin/actions/workflows/ci.yml/badge.svg)

A librime plugin that lets a schema extend the engine with JavaScript. It
provides the same four component types as librime-lua, but the script contract
is ES modules and plain data rather than a mirrored C++ API. Views carry
JavaScript string offsets, and the `rime` module adds `dictionary`, `reverse`,
`userDictionary`, `projection` and `store` for static data, learning and
component state:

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

```yaml
# *.custom.yaml
patch:
  engine/translators:
    - js_translator@date_translator
```

## Component types

| Type | Handler | Purpose |
| --- | --- | --- |
| `js_translator` | `translate(input, segment)` | produces candidates |
| `js_filter` | `filter(translation)`, optional `tagsMatch(segment)` | rewrites candidates lazily |
| `js_processor` | `process(key)` | handles raw key events |
| `js_segmentor` | `segment(segmentation)` | recognises segments |

The part after `@` is a module specifier. A bare name is looked up in the
current schema's directory first: `<user data>/js/<schema id>/<name>.js`, then
the same under the shared data directory, then the flat
`<user data>/js/<name>.js` and its shared counterpart. A schema therefore
writes `js_translator@date_translator` and keeps the file at
`js/<schema id>/date_translator.js`; the directory supplies the scope.

An explicit path (`./name.js`, `sub/name`, `../shared/name`) is resolved from
the js root and is never schema-scoped, so one schema can name another schema's
file. A second `@` names an instance alias, which becomes the config section;
without one the section is the module identity. `rime.js` can still hold
several components as named exports. Lua's leading `*` is not supported; drop it
when porting a schema.

## Documentation

| Document | Audience and content |
| --- | --- |
| [`doc/js-api.md`](doc/js-api.md) | the contract: handlers, data objects, `Context`/`Config`/`Schema`/`Engine`, errors and lifetime |
| [`sample/`](sample/) | runnable components, and the schema patch that enables them |
| [`doc/porting.md`](doc/porting.md) | how the Lua components were judged, the capabilities a new port can use, and what stays out |
| [`doc/design.md`](doc/design.md) | why the API has this shape, what it rejects, and what that costs |
| [`doc/benchmark.md`](doc/benchmark.md) | the performance and memory baseline, and how to run it |
| [`doc/contract-tests.md`](doc/contract-tests.md) | the tests that lock the surface and behaviour, plus the mutations that break them |
| [`doc/testing.md`](doc/testing.md) | running a component in Node without building librime, and what the test host does not model |
| [`doc/naming.md`](doc/naming.md) | how names are chosen, the rime mapping, and the one-name-per-concept rule |
| [`contrib/rime.d.ts`](contrib/rime.d.ts) | the `rime` module's types, for editors and `tsc --checkJs` |
| [`contrib/jsconfig.json`](contrib/jsconfig.json) | a starting point for type-checking components under `<user data>/js/` |
| [`doc/windows-abi.md`](doc/windows-abi.md) | which librime symbols a Windows plugin cannot link, and what this one does instead |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | working on the C++ side: source map, adding a member, tests, release |
| [`AGENTS.md`](AGENTS.md) | commands, boundaries and the doc map for agents and new contributors |
| [`llms.txt`](llms.txt) | a compact index of these documents for LLM tools |
| [`.opencode/skills/librime-js/SKILL.md`](.opencode/skills/librime-js/SKILL.md) | an OpenCode skill for writing or reviewing a component |

Start with `doc/js-api.md`; read `doc/porting.md` before rewriting a Lua
component, because the existing implementation may be working around a limit
that is better left as one. Read `doc/naming.md` before adding a name, and
update `contrib/rime.d.ts` with it.

## Types and IDE support

[`contrib/rime.d.ts`](contrib/rime.d.ts) declares the `rime` module. It is read
by the editor's JavaScript language service, so a component stays plain
JavaScript. An installed plugin puts the declaration and a starter
`jsconfig.json` under its data directory (`<prefix>/share/rime-js/` on Unix);
from a checkout, copy them:

```bash
mkdir -p "<user data>/js/type"
cp contrib/rime.d.ts "<user data>/js/type/rime.d.ts"
cp contrib/jsconfig.json "<user data>/js/jsconfig.json"
```

Open `<user data>/js/` in an editor with the TypeScript language service.
`checkJs` reports typos and provides completion; nothing is loaded at runtime.
Annotate the factory and handler once to type their arguments:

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

`engine.context.` and `segment.` now complete, and a removed name such as
`context.getCandidate` is reported. `// @ts-check` is optional when `checkJs`
is on.

## Requirements

- librime 1.19.0 or newer, on every platform and in both build modes;
  `ENABLE_EXTERNAL_PLUGINS=ON` is needed for a separately built plugin (not on
  Windows; see below). 1.19.0 is the first release with `Spans::vertices()` and
  with the `ReverseDb` exports, so `candidate.syllables`,
  `composition.syllables`, `reverse()` and `reverseFile()` need no version
  check. The formal cross-platform baseline is the merged build at 1.19.0;
  external plugins have the capability limits listed in `doc/windows-abi.md`.
- quickjs-ng, bundled as a submodule and linked statically into the plugin
- ECMAScript 2026 as the language baseline; a component must not rely on a
  feature standardized later, even when the bundled engine implements it
- CMake 3.25 or newer, which is what librime itself requires; the plugin's own
  `cmake_minimum_required` is lower because it is only ever a subdirectory

## Building

The plugin is built as part of a librime tree:

```bash
git clone --recurse-submodules https://github.com/WhiredPlanck/librime-js-plugin
ln -s "$(pwd)/librime-js-plugin" /path/to/librime/plugins/js-plugin
cd /path/to/librime
cmake -B build -DBUILD_MERGED_PLUGINS=OFF -DENABLE_EXTERNAL_PLUGINS=ON
cmake --build build
```

librime merges plugins by default, so the external build has to turn that off.
The result is `build/lib/rime-plugins/librime-js.so`, with the JavaScript
engine inside it.

A merged build (`-DBUILD_MERGED_PLUGINS=ON -DENABLE_EXTERNAL_PLUGINS=OFF`) works
on every platform and produces no separate file; the plugin is part of
`librime`. On Windows this is the only mode, because Rime cannot load external
plugin libraries there yet.
That mode also means a plugin test has to link the plugin's objects against
`rime.lib`; [`doc/windows-abi.md`](doc/windows-abi.md) records what rime does
not export and how this plugin avoids it.

## Installing

`cmake --install build` copies the plugin to `<libdir>/rime-plugins/`, the
directory rime scans at startup, and installs `rime.d.ts` with `jsconfig.json`
under `<prefix>/share/rime-js/` on Unix. A merged build has no plugin file to
install; it ships as part of the librime library. To update an installed copy, replace
the file and restart the input method; scripts under `<user data>/js/` are read
at deploy time and need no reinstall.

The file name and the module name have to agree: `librime-js.so` provides the
module `js`, and rime derives the module name from the file stem. An old
`librime-quickjs.so` left in that directory registers a second, stale module,
so remove it when upgrading.

## Tests

The tests run as part of the host project's ctest run:

```bash
cmake -B build -DENABLE_EXTERNAL_PLUGINS=ON -DBUILD_TEST=ON
cmake --build build
ctest --test-dir build -R rime-js
```

They cover the runtime, the four component types against a real engine, and
every shipped sample, including components ported from existing schemas. This
keeps the documentation, the samples and the code in step.

Without a librime build, the JavaScript test host runs a component's handlers in
Node:

```bash
npm test
```

It maps `rime` to `test/js/rime.js`, so the component runs unchanged; see
[`doc/testing.md`](doc/testing.md) for the harness, what it models and what it
leaves to the C++ tests. The host is a test double; a release still needs a run
inside librime.

When Python 3 is available, ctest also registers `rime-js-api-coverage`, which
compares `contrib/rime.d.ts` with the binding tables. A name that exists in only
one of them fails the test; see [`doc/naming.md`](doc/naming.md).

A build with external plugins also registers `rime-js-console-smoke`, which
loads the built plugin through rime's C API console and commits a few results.
Run it directly with `test/console-smoke.sh <build-dir>`; see
[`doc/contract-tests.md`](doc/contract-tests.md#console-smoke).
Where fcitx5, fcitx5-rime and the Python D-Bus bindings are installed, ctest
also registers `rime-js-fcitx5-smoke`. It starts a private fcitx5 session and
checks that typing through the DBus input context commits a translation from
the plugin; see
[`doc/contract-tests.md`](doc/contract-tests.md#fcitx5-smoke).

## Benchmarks

Load time, steady-state latency and resident memory have an opt-in baseline:

```bash
cmake -B build -DRIME_JS_BUILD_BENCHMARKS=ON
cmake --build build --target rime-js-benchmark
python3 plugins/js-plugin/tools/run-benchmark.py \
  --binary build/plugins/js-plugin/benchmark/rime-js-benchmark --check
```

The budgets and the case list are in
[`doc/benchmark.md`](doc/benchmark.md).

## What the runtime does not have

The embedded engine has no `Intl`, no `Temporal` and no `structuredClone`, and
the host provides no timer. `Intl` (ECMA-402) and `Temporal` (ES2026) are in the
target runtime but not in this quickjs-ng build; feature-detect or use `Date`.
`console` writes to rime's log; `dispose()` and `Symbol.dispose` are both in
the ES2026 baseline, and `using` works inside a script. See
[`doc/js-api.md`](doc/js-api.md#runtime) for what to use instead.

## License

The plugin core is Apache-2.0; see [`LICENSE`](LICENSE). The example components
in [`sample/js`](sample/js) are GPL-3.0-only (see
[`sample/js/LICENSE`](sample/js/LICENSE)), because several are derived from
GPL-3.0 schemes; a frontend that does not ship the examples is unaffected.
Third-party components and the schemes the samples were written from are listed
in [`THIRD_PARTY.md`](THIRD_PARTY.md); user-visible changes are in
[`CHANGELOG.md`](CHANGELOG.md).
