# Working in this repository

librime-js adds `js_translator`, `js_filter`, `js_processor` and `js_segmentor`
to librime. Components are ES modules; the runtime passes plain data and a
narrow `rime` module. The contract is [`doc/js-api.md`](doc/js-api.md), the
current `rime.apiVersion` is 2.

If the task is writing, reviewing or porting a component, read
[`.opencode/skills/librime-js/SKILL.md`](.opencode/skills/librime-js/SKILL.md)
first. For work on the runtime, bindings or tests, read
[`CONTRIBUTING.md`](CONTRIBUTING.md). This page covers the repository around
both.

## Commands

Component work needs no librime build:

```bash
npm test                       # Node 22+, runs test/js
node --check sample/js/foo.js  # syntax only
```

The C++ side is built inside a librime tree. Link this checkout as
`plugins/js-plugin`, then:

```bash
cmake -S <librime> -B <librime>/build \
  -DBUILD_MERGED_PLUGINS=OFF -DENABLE_EXTERNAL_PLUGINS=ON -DBUILD_TEST=ON
cmake --build <librime>/build
ctest --test-dir <librime>/build -R rime-js
```

On Windows the plugin is built merged (`-DBUILD_MERGED_PLUGINS=ON
-DENABLE_EXTERNAL_PLUGINS=OFF`); [`doc/windows-abi.md`](doc/windows-abi.md)
explains the symbol limit.

Format touched C++ with `clang-format -i`; the repository's `.clang-format`
decides the style. After a C++ build, run `tools/check-windows-abi.sh <librime>/build` if
the change touches librime calls. CI builds librime `master`; the declared
minimum is 1.19.0, so keep both working.

## Boundaries

- Do not add a librime symbol the plugin needs unless it is exported by 1.19.0
  in both build modes. Keep librime calls in `src/compat/`; a gear header is
  only acceptable when it uses inline members and exported symbols.
- The API is stable at `apiVersion` 2. A breaking change needs a version bump,
  `doc/design.md`, `CHANGELOG.md` and `contrib/rime.d.ts`.
- Never edit `deps/`, `plugins/lua/`, or the surrounding librime checkout.
  The only submodule is quickjs-ng.
- The core is Apache-2.0; `sample/js/` is GPL-3.0-only. Do not move GPL-derived
  code into the core, and do not add a runtime npm dependency.

## What to update

| Change | Also update |
| --- | --- |
| A sample component | `sample/README.md`; a test in `test/js/samples.test.js` (and `test/processor_test.cc` if it needs an engine) |
| A new API or member | `contrib/rime.d.ts`, `doc/js-api.md`, `doc/contract-tests.md`, the api-coverage test |
| A port and its decision | `doc/porting.md` (the corpus table and the component note) |
| User-visible behaviour | `CHANGELOG.md` |

`npm test` covers the host and the samples; the C++ tests cover real
dictionaries, deployment and the gear proxies. A release also needs
`ctest -R rime-js`.

## Documentation

- [`CONTRIBUTING.md`](CONTRIBUTING.md) — source map, adding a binding member,
  test layers and the release check.
- [`doc/js-api.md`](doc/js-api.md) — the contract.
- [`sample/README.md`](sample/README.md) — what each sample shows and the
  settings it reads.
- [`doc/testing.md`](doc/testing.md) — the JS host and its limits.
- [`doc/porting.md`](doc/porting.md) — judging a Lua component before porting.
- [`doc/design.md`](doc/design.md) — why the surface is shaped this way.
- [`llms.txt`](llms.txt) — a compact index for LLM tools.

## Writing

English, plain and specific. Comments explain why; the code already says what.
Keep doc claims testable and current. Commit messages are imperative and cover
one concern.
