# Changelog

All notable changes to the plugin. The package version, the git tag and
`rime.apiVersion` are separate: `apiVersion` changes only when a script written
for the previous contract breaks.

## [0.5.1] - 2027-01-01

### Changed

- Hot bindings reuse pre-interned property atoms, native query snapshots are
  built directly into a JS array, candidate views borrow the shared lease, and
  composition input is shared rather than copied per view. Per-candidate call
  scopes also avoid lease locks. A new `filter/identity` benchmark guards the
  pass-through bridge overhead.
- `sample/js/sort_by_pinyin.js` parses readings without a regexp or temporary
  array per candidate. `sample/js/aux_lookup_filter.js` uses a typed-array
  index and avoids unnecessary allocations during matching and variant lookup.

## [0.5.0] - 2026-12-31

### Added

- A [files, static data and caches guide](doc/files.md) covering distributed
  tables, atomic replacement with `std`/`os`, rebuildable binary caches,
  synced user-dictionary records and text-preserving YAML edits.
- From a `commit` callback, `context.showOnEmpty(tags?)` requests a zero-length
  placeholder segment for the next empty-input composition update. Optional
  tags scope it to translators, filters and processors; multiple calls merge
  their tags, and the request is dropped if input arrives before the update.
- A safe JavaScript expression evaluator sample in
  `sample/js/utils/expression.js` and `sample/js/utils/expression/`, with
  `expression()`, `parse()`, `formatValue()`, whitelisted `Math`/`Number`/
  `Object`/`Array`/`String`/`Boolean` built-ins, extension functions and
  constants, and configurable source/AST/step/depth/string/array limits. It
  parses to an immutable AST and interprets it without `eval` or `Function`;
  see `doc/expression.md`.
- `sample/js/calculator_translator.js` now uses the safe JavaScript expression
  evaluator and supports `result_comment`, `equation_comment` and
  `error_comment`; its YAML keys follow `show_prefix` snake_case.
- `schema(id)` reads a deployed schema or dot-prefixed top-level config as an
  independent `Schema` snapshot and returns `null` when unavailable; for
  example, `schema(".default")` reads `default.yaml`.
- `configFile(file)` opens a YAML config file as a `ConfigFile` with all
  `Config` methods plus explicit `save()` using atomic replacement. Relative
  paths resolve under `<userDataDir>/`, absolute paths are used as given,
  missing files start empty, and malformed YAML throws.
- `opencc(config)` opens an OpenCC 1.0 JSON converter with `convertText()`,
  `convertWord()` and `randomConvertText()`. Relative config names resolve
  under `<userDataDir>/opencc/` then `<sharedDataDir>/opencc/`, absolute paths
  are used as given, and `.ini` or missing configs throw. Configs that exist
  but fail to load keep librime's logging and no-op fallback behavior.
- `candidate.kind` exposes the concrete native candidate class
  (`"sentence"`, `"phrase"`, `"simple"`, `"shadow"`, `"uniquified"`,
  `"other"`), and `candidate.phrase` returns frozen
  `{ language, weight, commitCount }` metadata for a genuine native `Phrase`
  (including `Sentence`) or `null`. Neither field enters `toJSON()`, and
  `with()` produces a shadow view that keeps `genuine.phrase`.
- `Dictionary.decode(candidate)` decodes a candidate view's genuine native
  phrase code to a fresh syllable array or `null`;
  `Dictionary.candidate(spec)` builds an opaque native phrase bound to the
  dictionary language, accepting `spellings` and/or `customCode`, plus
  optional `weight` and `commitCount`.
- `Dictionary` and `UserDictionary` lookup entries expose `spellings` and
  `commitCount`; candidate specs accept optional `weight` and `commitCount`
  (`DictEntry::weight` and `commit_count`, separate from candidate `quality`).
  Score internals such as `remainingCodeLength` remain out of the contract.
- `getInstallationId()` reads `installation_id` from
  `<userDataDir>/installation.yaml` on every call, returning `null` when the
  file is missing, invalid or has no non-empty value. Unlike `userId`, it is
  not a startup snapshot.
- `componentData(engine, { name, scope })` opens a component-owned data
  directory under `js-data/schema/<schemaId>/<name>/` or
  `js-data/user/<name>/`, with `list()`, `exists()`, UTF-8 `readText()` /
  `writeText()`, binary `readBytes()` / `writeBytes()` and `remove()`.
  Writes use atomic replacement, paths stay inside the directory, and the
  files are not `.userdb` databases or part of Rime user-dictionary sync.
- `Candidate.queryRange` exposes the half-open span in the query input that
  produced a candidate from `engine.translator().query()` or `iterate()`. It
  uses query-input JavaScript string indices and survives `with()` and
  `genuine`.
- `engine.translator(...).iterate(input, segment?, limit?)` lazily yields native
  translator candidates, running to exhaustion by default and releasing the
  translation on `return()` or a `for...of` break. `query()` remains a
  materialised snapshot.
- `userDictionary(...).candidate({ text, customCode, ... })` returns an
  opaque candidate output that Rime's native memory learns on commit and
  deletes with the candidate. `candidate.with()` preserves that identity.
- `candidate.with({ start, end })` rewrites a candidate view's range in
  `context.input` indices without losing the genuine candidate used for
  learning and deletion. The view's syllables follow the overridden range.
- `context.on(name, callback, { order })` accepts `"before"` or `"after"`
  (default) to run a subscription before or after Rime's own event handling.
  A `select` callback in the `"after"` phase may call `setInput()` to rewrite
  the input after Rime has handled the selection.

### Changed

- The `random_tools` sample now reads `/dev/urandom` with rejection sampling
  for passwords and omits password candidates when the system random device is
  unavailable; UUID and ULID remain `Math.random` identifiers. Porting guidance
  now covers replaying candidate views without losing identity.
- Native wrapper documentation now describes `engine.processor()` and
  `engine.translator()` as registry lookups for any registered Rime component,
  including external native modules.
- The calculator sample now evaluates JavaScript expression semantics rather
  than a Lua-like grammar, so `=1/0` yields `Infinity`, `1 + "2"` yields
  `"12"`, and `showPrefix` in its schema config is renamed to `show_prefix`.

### Fixed

- Script errors that begin as a `TypeError`, `RangeError` or `InternalError`
  keep that class and their stack when they pass through C++; messages no
  longer repeat the error class as a prefix. Reading an error whose `name`,
  `message` or `stack` was replaced by a throwing accessor no longer loses the
  original failure.
- `context.reopenPreviousSegment()` and
  `context.reopenPreviousSelection()` are declared as returning `boolean` in
  `rime.d.ts` and the API guides, matching what they have always returned.
- Native candidate views snapshot phrase language metadata instead of keeping a
  pointer owned by the translator; `query()` and `iterate()` validate limits;
  event callbacks keep their component scope for nested subscriptions; and
  `componentData()`, `configFile()` and `opencc()` reject paths that escape
  their allowed roots or write through symlinks.
- The expression evaluator carries limits into synchronous host callbacks and
  bulk array/string operations, validates replacement expansion sizes before
  allocating, and rejects duplicate arrow parameters and legacy octal escapes.
- The JavaScript test host scopes subscriptions created in handlers and event
  callbacks to their component, applies the documented handler and event error
  fallbacks, enforces context permissions, matches native config list/scalar
  and index conversions, and rejects componentData symlink escapes.
- Native config list-index parsing rejects overflow, componentData rejects
  symlinked component directories, and benchmark I/O failures exit non-zero
  instead of printing an empty result.
- `user_pin` and `sharded_pins` scope prompts and learned pins to the active
  segment, avoid duplicate upstream candidates, validate settings and keep
  shard files deterministic and recoverable after corruption. `input_stats`
  ignores blank installation labels, validates date prefixes and requires
  integer counters.
- Candidate dictionary-code encoding resolves canonical syllable strings
  through the dictionary's primary table metadata instead of prism spelling
  ids, so `script_translator` learning encodes real dictionary syllables.
- `userDictionary().candidate()` learns through `script_translator` as well as
  `table_translator` by encoding space-separated syllable codes into the
  dictionary's syllable ids.
- `refreshNonConfirmedComposition()` and `clearNonConfirmedComposition()` are
  rejected in `{ order: "before" }` option/property callbacks, where Rime has
  not yet updated the component conditions.
- Candidate range validation rejects indices inside a surrogate pair; the
  JavaScript test host now matches native zero-length syllable spans and
  unknown syllables.
- `engine.translator().query()` reports candidate `start` and `end` in
  `context.input` indices when the query string is shorter than the
  composition or the queried segment starts later in the input.

## [0.4.1] - 2026-12-25

### Added

- `RIME_JS_USE_SYSTEM_QUICKJS` CMake option to build against a system
  quickjs-ng found through its CMake package or pkg-config. It defaults to `ON`
  on Linux and `OFF` elsewhere, and requires quickjs-ng 0.18.0 or newer.

### Changed

- Update bundled quickjs-ng from 0.18.0 to 0.19.0.

## [0.4.0] - 2026-12-25

Requires librime 1.19.0 or newer on every platform.

### Added

- `candidate.syllables` and `composition.syllables`: half-open ranges in the
  same coordinates as `candidate.start`/`end`, built from `Spans::vertices()`.
- `reverse()` and `reverseFile()` open `ReverseDb` from the schema's staging or
  prebuilt directory; `reverse().lookup(text)` and `lookupStems(text)`.
- `dictionary(engine, { namespace })` and
  `userDictionary(engine, { namespace })` reach the dictionaries of a named
  namespace.
- `engine.processor(name, { namespace })` and
  `engine.translator(name, { namespace })` compose a built-in gear.
- `segment.selectedCandidate` reads the selected candidate of any segment.
- `store(name)` keeps JSON values, has `keys()`, one store per name, a versioned
  file and an atomic write.
- `engine.shared`: one prototype-free object per engine, retained by each
  component and dropped with the last one.
- A JavaScript test host (`test/js/`) that implements the documented `rime`
  module, so components can be tested with `npm test` without building librime.
- Sample ports `partial_commit`, `force_upper_aux` and `numpad_select`, plus the
  rime-frost auxiliary-code filter.
- An opt-in load, latency and memory benchmark.
- A Windows ABI export manifest and `tools/check-windows-abi.sh` guard, for
  checking plugin objects against the 1.19.0 `rime.dll` symbols.
- Chinese translations of the README and the user-facing documentation.

### Changed

- Minimum librime is 1.19.0; `Spans::vertices()` and the `ReverseDb` exports
  ship in that release.
- `store` rejects values that are not JSON and no longer treats `undefined` as
  delete; `entries()` returns a prototype-free object.
- `engine.shared` is released with the last component of the engine, so state
  no longer outlives the components that used it.

### Removed

- `rime.time`; use the component's own timing or `Date`.

### Breaking

- `apiVersion` is now `2`. A script written for version 1 must:
  - call `store.delete(key)` instead of `store.set(key, undefined)`;
  - keep only JSON values in a store;
  - not rely on `engine.shared` surviving every component.
