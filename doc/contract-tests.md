# Contract tests

English | [简体中文](contract-tests.zh-CN.md)

Contract tests cover plugin behaviour, public names and real-process smoke
paths. They run unconditionally with:

```bash
ctest --test-dir build -R rime-js
```

## Where tests live

- `test/contract_test.cc`: behaviour tests for handlers, candidates, config,
  context, events, lifetime and module loading.
- `test/gear_api_test.cc`: checks the exported `rime` surface and names that
  must stay absent, including `componentData` types and factories, dictionary
  entry metadata and phrase construction, decode and candidate metadata, plus
  `userDictionary().candidate()` validation, materialisation and native
  learning/deletion.
- `test/schema_test.cc`: composes a whole schema through the plugin.
- `test/js/`: the Node test host and sample tests. It runs separately with
  `npm test`; see [testing without librime](testing.md).

The tests and samples here stay neutral so no schema's files or data become
part of the plugin. Schema-specific ports are not part of this repository.

## Adding a behaviour test

Reuse `GearTest` from `test/gear_fixture.h`. Helpers such as `Texts()`,
`Comments()`, `CommitHistoryText()`, and the log helpers in `test/log_file.h`
keep output assertions short.

Most tests drive a gear directly over a hand-built translation:

- `filter.Apply(source, &candidates)` for a filter;
- `translator.Query(input, segment)` for a translator.

They need no deployed dictionary or full session. Use `SchemaTest` only when
the test is about plugin wiring or a complete schema.

Each test process gets its own data and log directory
(`rime-js-test-env-<pid>`), so binaries can run in parallel. Do not use
`rime/log_sink.h`: `SetLogSink` is not available on upstream `master`.

When changing behaviour, cover the relevant public contract:

- translator, filter and segmentor return values and exception fallback;
- native translator query snapshots, lazy iteration, limits and cleanup;
- native candidate `queryRange` coordinates, preservation and nullable fallback;
- lazy candidate streams, lookahead, replay and cleanup;
- candidate identity, `with()` field and range overrides, views, expiry and plain data;
- candidate `kind`/`phrase` metadata, shadow/genuine inheritance and JSON exclusion;
- dictionary entry `spellings`/`commitCount`, `dictionary().decode()` and
  `dictionary().candidate()` validation, language resolution, metadata and
  native phrase materialisation;
- learnable candidate specs, `weight`/`commitCount`, native phrase
  materialisation and user-dictionary learning/deletion;
- config paths, list indices and value conversion;
- context reads, composition actions, empty-input placeholder segment requests
  and entry-point permissions;
- event subscriptions, errors and destruction;
- module resolution, aliases, identity and config namespaces;
- `engine.shared`, `store`, `componentData` and file/path/UTF-8 validation;
- JavaScript string indices, syllable boundaries and lifetime errors.

Tests should assert public effects, not precise log wording. The learning
identity check uses `Candidate::GetGenuineCandidate`: a yielded upstream
`Phrase` must remain the same object. It does not need a real dictionary or
user-dictionary write.

## Surface tests

`test/gear_api_test.cc` reads the module at runtime and checks both the
exported list and forbidden names. Additions such as `Config.saveToFile`,
generic constructors, `Menu`, `Context.setComposition` or score internals such
as `remainingCodeLength` must fail these tests.

When adding an API member, update the [API documentation](js-api.md),
`contrib/rime.d.ts`, binding tables and the surface test together.

## Smoke tests

The console smoke test needs a build with `ENABLE_EXTERNAL_PLUGINS=ON` and
`rime_api_console`. It deploys a schema in a temporary directory, loads the
plugin through `rime_api_console`, and checks a translator, filter, processor,
key binding, segmentor and committed text in real sessions:

```bash
test/console-smoke.sh <build-dir>
```

When both requirements are present, ctest registers
`rime-js-console-smoke`. Console input is a key sequence, so named keys need
braces: `{space}` and `{F4}`, not `space`.

If `fcitx5`, `fcitx5-rime`, `dbus-run-session`, Python D-Bus and PyGObject are
installed, ctest also registers `rime-js-fcitx5-smoke`. The test starts a
private fcitx5 session, types through D-Bus and checks that the date from
`date_translator.js`, after a filter rewrite, is committed. It needs no display
server and is skipped when the dependencies are missing. It does not replace
trying a desktop input method in a GUI application.

The test host has its own limits and unsupported APIs; see
[testing without librime](testing.md).

## Not covered by contract tests

- Exact log text, except that a harmless declined translator must not log an
  error.
- Production dictionary or user-dictionary contents; tests use temporary
  fixtures and databases.
- Internal C++ names outside the surface test.
- `js_formatter` or `js_grammar`; they are not part of the contract.
- A cross-component event bus; it is out of scope.
