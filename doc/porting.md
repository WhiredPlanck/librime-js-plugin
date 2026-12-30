# Porting existing components

English | [简体中文](porting.zh-CN.md)

Port a component from its behaviour, not from its original file structure. The
contract is in the [JavaScript component API](js-api.md); the samples in
[`sample/`](../sample/) show the supported patterns.

## Workflow

1. Write down what the component observes, decides, emits, keeps between
   rounds, and does on failure.
2. Match each need to an API member. If it seems to need a raw database,
   `eval`, dictionary entries or async handlers, check the
   [design notes](design.md) before adding a workaround.
3. Implement the smallest JavaScript that satisfies the behaviour. Test it with
   the [Node test host](testing.md) and add the case to
   `test/js/samples.test.js`.
4. Add a C++ test only when the behaviour depends on a real dictionary,
   deployment or key routing.
5. Record deliberate differences from the original and update the sample
   README.

Classify the component first. A **product** component would still be needed in
a perfect host, so its needs are candidates for API changes. A **workaround**
exists only because the host lacks something; fix the host or record the
limitation instead of making the workaround part of the contract. **Packaging**
or logging scripts do not need component APIs.

The API was shaped by porting Lua/qjs components from real schemas. Those
schema-specific ports and their data are not part of this repository; it keeps
one representative sample per capability instead.

## Lua and qjs conversions

| Original pattern | Current API |
| --- | --- |
| `constructor(env)` / `finalizer()` | `create({...})` / `dispose()` |
| `new Candidate(...)` or a mutable candidate | a plain candidate spec, `candidate.with({...})`, `dictionary().candidate(spec)` for a native phrase, or `userDictionary().candidate(spec)` when Rime should learn it |
| generator `return iter` to pass upstream through | `yield* iter` |
| Lua leading `*`, role suffixes (`*T`, `*F`, `*P`) | remove; the component type is in the prescription |
| Lua dotted `require` names | relative imports inside ES modules |
| `*module*export` naming one file used in several roles | one module instance per component; branch on `kind` and `namespace` in `create()` (see `sample/js/user_pin.js`), or use named exports from `rime.js` |
| writing `segment.selected_index` directly | `context.highlight(index)`; it clamps the index, fires `update` rather than `select`, and leaves the segment status unchanged |
| npm dependency | vendor or bundle it; bare `node_modules` resolution is not available |

If a port needs to preserve a candidate's learning identity, yield the upstream
view unchanged or use `candidate.with(...)`; do not rebuild an equivalent
object. One module can fill several roles or instances: `create({ kind,
namespace })` receives both, so the sample checks `kind` and reads its settings
under `namespace`. A schema can also register the same module more than once
with `module@alias`.

## Capability map

| Porting task | API |
| --- | --- |
| Read input, caret, preedit, selected candidate or commit text | `context` reads, `getPreedit()`, `getCandidatePreview()`, `commitHistory` |
| Walk segments or inspect the composition | `context.segment`, `context.segments`, `context.composition` |
| Rewrite candidate text, comment, preedit or range | `candidate.with({ text, comment, preedit, start, end })` |
| Reorder or hide candidates with lookahead | filter iterable |
| Read schema config, including nested paths | `config.get(path)` and typed getters |
| Read another deployed schema or top-level config | `schema(id)` returns an independent `Schema` snapshot, or `null`; dot-prefixed ids read top-level files such as `".default"` |
| Load, change or explicitly save a YAML config file | `configFile(file)` with `Config` methods and `ConfigFile.save()` |
| Keep per-component or per-engine state | `create()` closure, `engine.shared` |
| Persist small records | `store`, or `std` for author-managed files |
| Static dictionary, reverse lookup, user dictionary | `dictionary()`, `reverse()`, `reverseFile()`, `userDictionary()` |
| OpenCC text conversion | `opencc()` with `convertText()`, `convertWord()`, `randomConvertText()` |
| Build a candidate that Rime learns | `userDictionary().candidate(spec)` |
| Build a native phrase with dictionary spellings | `dictionary().candidate({ spellings, ... })` |
| Parse key bindings | `parseKey()`, `parseSequence()` |
| Subscribe to events, switch schema or inject keys | `context.on()`, `engine.applySchema()`, `engine.processKey()` |
| Wrap a built-in component | `engine.processor(name, { namespace })`, `engine.translator(name, { namespace })` |
| Read syllable boundaries | `candidate.syllables`, `composition.syllables` |
| Read the query span of a native candidate | `candidate.queryRange` |
| Read the concrete candidate class or phrase metadata | `candidate.kind`, `candidate.phrase` |
| Decode a native phrase's dictionary spellings | `dictionary().decode(candidate)` |
| Read or build a raw dictionary entry | `dictionary().lookup()` returns entry copies with `spellings` and `commitCount`; build phrases with `dictionary().candidate({ spellings, customCode, ... })` |

## Common porting patterns

- **Rewrite only presentation.** Use `candidate.with({ text, comment, preedit,
  start, end })`. A filter that changes text or extends a candidate's range can
  keep the dictionary candidate intact; learning still uses `genuine`.
- **Inspect native candidate metadata.** Use `candidate.kind` for the concrete
  class and `candidate.phrase` for a genuine native phrase's language, entry
  weight and commit count; both are read-only, and a filter shadow reports
  `phrase: null` while `genuine.phrase` keeps the data. Use
  `dictionary().decode(candidate)` to obtain the genuine phrase's spelling
  tokens as a fresh array instead of reading a raw `DictEntry` or `Code`.
- **Build a native phrase.** `dictionary().candidate({ text, spellings,
  customCode, ... })` constructs a `Phrase` bound to the dictionary language
  (resolved like Rime's `Memory`); `spellings` are encoded into the dictionary
  code, while `customCode` is stored verbatim. `weight` is the entry weight,
  separate from candidate `quality`; `commitCount` maps to
  `DictEntry::commit_count`. Use `userDictionary().candidate(spec)` when the
  schema's user dictionary should learn the produced word.
- **Convert text with OpenCC.** Open the config once in `create()` with
  `opencc("t2s.json")` (or another OpenCC 1.0 JSON config) and reuse the
  handle. Relative names resolve under the user then shared `opencc/`
  directories; an absolute path is used as given, and `.ini` or missing files
  throw. `convertText()` returns text unchanged when there is no conversion;
  `convertWord()` returns `null` when no dictionary entry matches. Catch the
  open error when the converter is optional, as Lua ports often do for a
  missing config.
- **Read another schema or save a YAML file.** Use `schema(id)` for an
  independent snapshot of a deployed schema config, or `schema(".default")`
  for a top-level file such as `default.yaml`; it returns `null` when
  unavailable and never changes the engine. For a component-owned YAML file,
  use `configFile(file)` and call `save()` explicitly to write changes back
  with atomic replacement. Relative names resolve under `<userDataDir>/` only,
  absolute paths are used as given, a missing file starts empty, and malformed
  existing YAML throws. Reopen the file after another writer changes it; keep
  `getInstallationId()` for read-only `installation.yaml` lookups.
- **Reorder or suppress.** Read the upstream iterable lazily, keep only as much
  lookahead as needed, and yield in the desired order. Yielding nothing drops
  a candidate. Per-component state belongs in the `create()` closure.
- **Wrap a built-in engine component.** Use
  `engine.processor(name, { namespace })` or
  `engine.translator(name, { namespace })`; the handle is called directly and
  is not registered in the chain.
- **Handle keys and edit the composition.** A processor can use the input
  editing methods, `setInput()`, `setCaretPos()` and the other processor-only
  actions from the API. Re-injected keys go through the chain again, so ignore
  your own injected keys.
- **Read a key binding.** Use `parseKey()` for `accept`, `parseSequence()` for
  `send_sequence`, and compare key codes and modifiers, not `repr` strings.
- **Teach Rime a component's own word.** Build it with
  `userDictionary(engine, { namespace }).candidate({ text, customCode, ... })`
  and yield it from a translator or filter; native memory then learns it on
  commit and deletes it with the candidate. Use `candidate.with()` in a filter
  to change presentation without losing that identity.
- **Persist component data.** Use `store(name)` for small JSON state, or
  `componentData(engine, { name, scope })` for component-owned files, compact
  tables, counter shards and exports. Static tables belong in the schema as
  dictionaries or reverse files; learned words belong in `userDictionary()`. A
  Lua `LevelDb` used only for a component's own records, such as per-code pin
  lists, can use `store()` for small data or `componentData()` for larger
  file-shaped data; it is not a way to reach Rime's user-dictionary database
  and does not need to mimic `.userdb` sync. `sample/js/user_pin.js` stores pin
  lists through one `store()` record shared by its processor, filter and
  translator. Keep `store` records small because each change rewrites the
  file; `componentData()` writes individual files atomically and keeps
  schema-scoped and user-scoped data separate. `sample/js/sharded_pins.js`
  shows hash-sharded schema data shared through `engine.shared`, and
  `sample/js/input_stats.js` shows date-sharded user data summed across
  installations. Read the current installation name with `getInstallationId()`
  instead of parsing `installation.yaml` in JavaScript or using `userId`; it
  reads the file on each call and returns `null` when no id is available.
- **Evaluate calculator input without `eval`.** There is no string-eval API;
  parse expressions with a bounded whitelist interpreter.
  `sample/js/calculator_translator.js` uses the safe JavaScript expression
  subset in `sample/js/utils/expression.js`; see
  [Safe JavaScript expressions](expression.md) for the supported language,
  limits and security rules, or import your own parser for another grammar.
- **Read the selected candidate's identity.** `context.segment.selectedCandidate`
  and `getCandidateAt(index)` return live candidate views with `genuine` and
  `with()`. `context.getSelectedCandidate()` returns only a plain copy, so use
  the view when a port needs learning identity or rewrites the original. In an
  event callback, re-read the live view unless the hook must run before Rime
  advances the composition; select hooks default to after Rime's handler, so
  use `{ order: "before" }` for pre-select work.
- **Move the menu selection after rewriting.** Call
  `refreshNonConfirmedComposition()` and then `context.highlight(index)`.
  `highlight()` returns `false` when the index is unchanged and fires `update`,
  not `select`; it is not a direct assignment to the old `selected_index`.
- **Stream native translator queries.** `engine.translator(name, { namespace })`
  exposes `iterate(input, segment?, limit?)` for lazy iteration and
  `query(input, segment?, limit?)` for a materialised snapshot (default 1,000).
  A Lua translator loop that breaks early or prefetches a few candidates should
  port to `iterate()`: it pulls one candidate per `next()`, closes the native
  translation when the loop breaks or `return()` is called, and runs to
  exhaustion when `limit` is omitted. Use `query()` for small menus or when the
  script needs every candidate anyway. See the benchmark cases in
  `doc/benchmark.md`.
- **Keep proxy query coordinates separate.** When a port calls a native
  translator with a transformed or longer proxy input, `candidate.start` and
  `candidate.end` remain indices into `context.input` for Rime placement. Use
  `candidate.queryRange` with the query string to read the consumed code or
  fill characters, and compute any quality penalty before yielding
  `candidate.with({ quality })`; native quality counts the proxy input and is
  not adjusted automatically. `with()` preserves `queryRange`.
- **Keep learning deliberate.** Plain candidates created by JavaScript are not
  learned by Rime. Use `userDictionary().candidate(spec)` when Rime should learn
  a component's own word and support its native delete/undo; to disable learning
  for an existing candidate, hide it from the menu instead of trying to cancel
  one entry. Native learning also requires a schema memory translator, and
  `private_mode` is still honoured.
- **Keep a component re-editable.** Set a segment's status back to `selected`
  before Rime commits it. `reopenPreviousSegment()` only reopens the trailing
  pending segment and is not an undo-confirm operation.
- **Cut a composition inside a segment.** Use `composition.syllables` and
  `input.slice`; the syllable ranges are JavaScript string indices.

## Data and state rules

Four data kinds have different owners:

- Static schema data: `dictionary()`, `reverse()`, `reverseFile()`. Read-only
  and shared by all users.
- Learned data: `userDictionary()`. `learn()` and `forget()` writes are
  explicit and immediate, not the current composition's native learning
  transaction; a candidate from `userDictionary().candidate()` is learned or
  deleted by Rime's native memory during that transaction.
- Component state: `store()`. Small JSON values, kept in memory and rewritten
  as one file on each change. It is not the user dictionary or a general
  `LevelDb` replacement.
- Component files: `componentData()`. Schema-scoped or user-scoped files under
  `js-data/`, with atomic per-file replacement. They are not `.userdb`
  databases, are not learned data and are not part of Rime's user-dictionary
  sync.

Do not put a large static table in `store` or the user dictionary. The
rime-frost auxiliary-code table is the reference case: about 40,000 rows fit
comfortably as a compact typed-array index, while a `Map` of code arrays costs
much more memory. See [design notes](design.md) for the numbers and storage
boundaries.

The original load-to-table path can be mapped as follows:

```text
Lua/Memory lookup       -> dictionary() or userDictionary()
Lua ReverseLookup       -> reverse() or reverseFile()
Lua Opencc              -> opencc()
Lua shared file table   -> static data in the schema, or a compact script index
Lua per-component state -> create() closure; store() for small JSON, componentData() for files
```

## Before treating a feature as missing

Check whether an existing API covers the same outcome. Common workarounds are:

| Apparent need | Available approach |
| --- | --- |
| Delete or suppress a dictionary entry | Filter by yielding nothing; persist marks in `store` when a processor must hide them across sessions. Real deletion stays a dictionary operation. |
| Test whether a candidate is learned | Check its `type` (`user_table`/`user_phrase`) unless the dictionary renames types. |
| Persist a small per-code list such as pins or counters | `store(name)` with one small JSON record shared by the components; see `sample/js/user_pin.js`. A LevelDb database used only for this is not exposed. |
| Persist larger component tables, exports or counter shards | `componentData(engine, { name, scope })`: relative-path text/binary files with atomic writes; schema or user scope, no userdb sync. |
| Move the selection after a filter reorders the menu | `refreshNonConfirmedComposition()` then `context.highlight(index)`. |
| Observe or override composition mode | Wrap `ascii_composer` with `engine.processor()` and delegate when needed. |
| Condition the selector on input or copy `popping` | Processor proxies over `selector` and `speller`; `schema.selectKeys` is writable. |
| Parse and inject keys for a context-dependent binding | `parseKey()`, `parseSequence()`, `engine.processKey()` and `context` state; stock `key_binder` only binds unconditional keys. |

## Syllable boundaries

Rime's `Phrase` exposes syllable boundaries through `Spans`. The plugin converts
the UTF-8 byte offsets to JavaScript string indices and exposes copies:

```text
candidate.syllables      -> Array<{ start, end }> | null
composition.syllables    -> Array<{ start, end }>
```

Ranges are ordered half-open spans. `composition.syllables` is the union of
selected candidates' spans and segment bounds. Scripts never receive `Spans`,
`Phrase` or a single candidate's dictionary entry; use `candidate.kind`,
`candidate.phrase` and `dictionary().decode(candidate)` for read-only metadata.

## Not available by design

- A raw `DictEntry`, `Phrase`, `Language` or syllable `Code` handle; lookups
  return copies and phrase code is readable only through
  `dictionary().decode(candidate)`.
- Raw `Memory`, `UserDb` or `LevelDb` access.
- Editing dictionary entries or cancelling learning for one candidate; hide a
  candidate from the menu instead.
- Reading through an earlier filter's rewrite; use `source` and the current
  output.
- A generic "move candidate to index n" helper. Ordering rules differ by
  component; share a JavaScript helper instead.
- `eval`/`load`, explicit GC, async or debounced handlers.
- Cross-component event buses. Components can share state through
  `engine.shared` and subscribe to Rime context events.

The full list of capabilities and the current Windows/ABI limits are in
[design notes](design.md) and [Windows ABI](windows-abi.md).
