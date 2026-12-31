# Contributing code

This repository is the plugin itself, not only the script API. The pages for
schema authors are in `doc/js-api.md` and the component checklist; this page is
for work on the C++ side: the runtime, bindings, gears and tests.

## Setup

The plugin is built as a subdirectory of a librime checkout:

```bash
ln -s "$(pwd)" /path/to/librime/plugins/js-plugin
cmake -S /path/to/librime -B /path/to/librime/build \
  -DBUILD_MERGED_PLUGINS=OFF -DENABLE_EXTERNAL_PLUGINS=ON -DBUILD_TEST=ON
cmake --build /path/to/librime/build
ctest --test-dir /path/to/librime/build -R rime-js
```

On Windows build merged (`-DBUILD_MERGED_PLUGINS=ON
-DENABLE_EXTERNAL_PLUGINS=OFF`); `doc/windows-abi.md` explains why. The
JavaScript tests need no librime: `npm test` from this repository.

Prerequisites: CMake 3.25, a C++17 compiler, librime's own Boost dependency,
Node 22 for `npm test`, Python 3 for the api-coverage test, and `clang-format`.
CI builds against librime `master`; the minimum is 1.19.0, so keep the code and
tests compiling against both. A change that only works on one of them is not
done.

## Source map

| Path | What lives there |
| --- | --- |
| `src/js_module.cc` | registers the four `js_*` component factories with rime, loads `rime.js` |
| `src/host.{h,cc}` | one process-wide `Runtime` and the `Classes` registered on it |
| `src/lib/js/` | the engine wrapper: `runtime`, `value`, `class`, `call`, `lease`, `iterable` |
| `src/bindings/` | the script-visible classes (`Context`, `Config`, `Candidate`, `Store`, ...) and the `rime` module tables |
| `src/compat/` | the few librime calls that need a shim, including the syllable helper |
| `src/gear/` | the translator, filter, processor and segmentor that call into JS |
| `test/` | the C++ layers below; `test/js/` is the Node host |
| `sample/js/` | complete components; `sample/rime.js` is the multi-component layout |

The path of a call: rime asks a gear for work, `GearBase` loads the module and
calls `create()`, the handler runs through `Runtime::Access`, and JS values are
converted at the `bindings` boundary. Views keep a `LeaseRef`; the gear revokes
the lease when the call or component ends.

## Adding a script-visible member

1. Decide the name and type first; `doc/naming.md` has the rules. If it exposes
   a new librime fact, check `doc/design.md` before writing code.
2. Add the member in the binding file, in its `kMethods` table.
   Use `Guard` so C++ exceptions become script errors.
3. Positions are JavaScript string indices. Convert rime's byte offsets with
   `bindings/offsets.{h,cc}`; do not do the arithmetic by hand.
4. Wrap views with `WrapHandle` and a `LeaseRef`; never keep a `JSValue` after
   the call that produced it.
5. Update `contrib/rime.d.ts`, `doc/js-api.md` and, for a new concept,
   `doc/naming.md`. The api-coverage test compares the declaration with the
   binding tables and will fail until they agree.
6. Add a contract test in `test/contract_test.cc` and a row in
   `doc/contract-tests.md`. If the JS host models the member, update
   `test/js/rime.js` and add a host test.

A behaviour that can be read or changed through the existing members does not
need a new one; check `doc/design.md` for the rejected shapes.

## Calling librime

Keep the call in `src/compat/`. A new symbol must be exported by librime 1.19.0
in both build modes; inline members and exported symbols are the exception, not
an invitation to include gear internals.

After building, check the layer against the Windows exports:

```bash
tools/check-windows-abi.sh /path/to/librime/build
```

The manifest in `tools/windows-exports.txt` comes from the 1.19.0 MSVC x64
`rime.dll`; regenerate it with `windows-abi-check.py --write-exports` when the
baseline changes. The merged build hides this problem, so the check is the
guard.

## Tests

| Target | Files | Covers |
| --- | --- | --- |
| `rime-js-test` | `runtime_test.cc` | quickjs runtime only, no librime |
| `rime-js-gear-test` | `contract_test.cc`, `gear_api_test.cc`, `module_test.cc`, `schema_test.cc` | the contract and the `rime` module against a real engine |
| `rime-js-gear-test` | `filter_test.cc`, `translator_test.cc`, `processor_test.cc`, `sample_test.cc`, `spec_test.cc` | each gear, the samples, and focused spec cases |
| `test/js/` | `host.test.js`, `samples.test.js` | the Node host and the samples without an engine |

Fix the layer that owns the behaviour: a conversion or lifetime bug belongs in
`contract_test.cc`, a gear loop in its own test file, a sample regression in
`sample_test.cc`. A test that passes with the behaviour removed is not useful.

Run one binary or one case while iterating:

```bash
./build/plugins/js-plugin/test/rime-js-gear-test --gtest_filter='ProcessorTest.*'
ctest --test-dir build -R rime-js-api-coverage
```

## Style

- `clang-format -i` on touched C++ files; the config is in the repository.
- Comments say why. The code already says what.
- Prefer the existing patterns: `an<T>`/`New<T>`, `Guard`, `Value`, leases.
- Commit messages are imperative and cover one concern; PRs should say what
  changed and what was run.

## Licensing of contributions

Contributions are accepted under the license of the directory they change:
Apache-2.0 for the core, GPL-3.0-only for `sample/js/`. By opening a pull
request you confirm you can license the change that way. There is no CLA.

Do not copy GPL-3.0 code into `src/`, and do not add a dependency that the
plugin has to ship; the core must stay usable by every frontend.

## Release

A release needs: `apiVersion` bumped only for a breaking contract change,
`CHANGELOG.md`, the license boundaries kept (`src/` Apache-2.0,
`sample/js/` GPL-3.0-only), a full `ctest -R rime-js`, and a Windows symbol
check when `src/compat/` changed.

## Where the documentation lives

| Question | Page |
| --- | --- |
| What a script can call | `doc/js-api.md` |
| Why the surface is shaped this way | `doc/design.md` |
| What each sample shows | `sample/README.md` |
| How the API was judged against real schemas | `doc/porting.md` |
| How files, caches and text YAML edits work | `doc/files.md` |
| How the Node host works | `doc/testing.md` |
| What the tests pin down | `doc/contract-tests.md` |
| Windows exports | `doc/windows-abi.md` |
