# Porting existing components

English | [简体中文](porting.zh-CN.md)

Port a component by its behaviour, not its original file layout. The contract is
in the [JavaScript component API](js-api.md), and the supported patterns are in
the [sample components](../sample/README.md).

## Workflow

1. Write down what the component reads, how it decides, what it emits, what it
   keeps across rounds, and what it does on failure.
2. Map each requirement to the API. If a requirement seems to need a raw
   database, `eval`, dictionary entries or an async handler, read the
   [design notes](design.md) first instead of inventing a workaround.
3. Write the smallest JavaScript that satisfies the behaviour. Test it with the
   [Node test host](testing.md) and add the case to `test/js/samples.test.js`.
4. Add a C++ test only when the behaviour depends on a real dictionary,
   deployment or key routing.
5. Record deliberate differences from the original component and update the
   sample documentation.

Classify the component first. A **product** feature is still needed when the host
is complete, so it can justify a new API. A **host workaround** exists only
because the host is missing something; fix the host or document the limitation
instead of turning the workaround into contract. **Packaging** or logging
scripts need no component APIs.

API v2 came from porting Lua/qjs components used by real schemas. The complete
schema ports and their data are not part of this repository; each capability has
one representative sample here instead.

## Lua and qjs conversions

| Original pattern | Current API |
| --- | --- |
| `constructor(env)` / `finalizer()` | `create({...})` / `dispose()` |
| `new Candidate(...)` or mutating a candidate directly | a plain candidate spec or `candidate.with({...})`; build native phrases with `dictionary().candidate(spec)`, or `userDictionary().candidate(spec)` when Rime should learn them |
| generator `return iter` to pass upstream through | `yield* iter` |
| Lua leading `*`, `*T`/`*F`/`*P` role suffixes | remove them; the component type comes from the declaration |
| Lua dotted `require` names | ES module relative imports |
| `*module*export` letting one file serve several roles | one module instance per component; branch on `kind` and `namespace` in `create()` (see `sample/js/user_pin.js`), or use named exports from `rime.js` |
| writing `segment.selected_index` directly | call `context.highlight(index)`; it clamps the index, fires `update` instead of `select`, and leaves the segment status unchanged |
| npm dependency | vendor or bundle it first; the loader does not resolve bare `node_modules` |

When a port must preserve a candidate's learning identity, yield the upstream
view unchanged or use `candidate.with(...)`; do not rebuild an equivalent object.
One module can serve several roles or instances: `create({ kind, namespace })`
receives both, so the sample branches on `kind` and reads settings under
`namespace`. A schema can also register the same module more than once with
`module@alias`.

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
| Wrap a registered native component | `engine.processor(name, { namespace })`, `engine.translator(name, { namespace })` |
| Read syllable boundaries | `candidate.syllables`, `composition.syllables` |
| Read the query span of a native candidate | `candidate.queryRange` |
| Read the concrete candidate class or phrase metadata | `candidate.kind`, `candidate.phrase` |
| Decode a native phrase's dictionary syllables | `dictionary().decode(candidate)` |
| Read or build a raw dictionary entry | `dictionary().lookup()` returns entry copies with `spellings` and `commitCount`; build phrases with `dictionary().candidate({ spellings, customCode, ... })` |

## Common porting patterns

### Candidates and native data

- **Change presentation only.** Use
  `candidate.with({ text, comment, preedit, start, end })`. Rewriting text or
  extending a candidate's range keeps the original dictionary candidate identity;
  learning still uses `genuine`.
- **Replay views, not field copies.** When a filter buffers candidates and yields
  them later in the same call, keep the upstream views and re-yield them
  unchanged or as `with(...)` views. Copying fields into plain objects creates
  new candidates with no `genuine`, `queryRange`, `syllables`, `kind` or
  `phrase`; Rime then silently stops learning or deleting the original word.
  Views from the filter's input are valid for its output stream; do not store
  them in `create()` state or carry them into another round.

  ```js
  const held = [];
  for (const candidate of translation) {
      held.push(candidate);
      if (held.length === 4) break;
  }
  for (const candidate of held) {
      yield candidate.with({ comment: `…${candidate.comment}` });
  }
  yield* translation;
  ```

  Store plain copies only when the candidates are intentionally display-only
  and losing native identity is acceptable.
- **Inspect native metadata.** Read `candidate.kind` for the concrete native
  class and `candidate.phrase` for a genuine native phrase's language, entry
  weight and commit count. Both are read-only; a filter shadow reports
  `phrase: null` while `genuine.phrase` keeps the data. Use
  `dictionary().decode(candidate)` to get the genuine phrase's syllables as a new
  array instead of trying to read a raw `DictEntry` or `Code`.
- **Build a native phrase.** `dictionary().candidate({ text, spellings,
  customCode, ... })` builds a `Phrase` bound to the dictionary language (resolved
  by Rime's `Memory` rules). `spellings` are encoded into the dictionary code,
  while `customCode` is stored verbatim. `weight` is the entry weight, separate
  from candidate `quality`; `commitCount` maps to `DictEntry::commit_count`. Use
  `userDictionary().candidate(spec)` when the schema's user dictionary should
  learn the generated word.
- **Let Rime learn a component-generated word.** Build it with
  `userDictionary(engine, { namespace }).candidate({ text, customCode, ... })`
  and yield it from a translator or filter. Native memory learns it on commit and
  removes it with the candidate. A filter can still change presentation with
  `candidate.with()` without losing the learning identity.
- **Reorder or hide candidates.** Read the upstream iterable lazily, keep only
  the lookahead you need, and yield in the target order. Yielding nothing hides a
  candidate. Keep component-private state in the `create()` closure.

### Keys, composition and events

- **Wrap a registered component.** Use
  `engine.processor(name, { namespace })` or
  `engine.translator(name, { namespace })`. `name` is looked up in Rime's
  component registry, so it may be a built-in component, an external native
  module, or a registered component not in the schema's chain. The returned
  handle is called directly and is not registered in the component chain.
  External native modules are not JavaScript; the plugin does not load them,
  and they must be installed and loaded by Rime with a compatible ABI (see
  [Windows ABI](windows-abi.md)).
- **Handle keys and edit the composition.** A processor can use the input
  editing methods and processor-only operations such as `setInput()` and
  `setCaretPos()`. Re-injected keys pass through the processor chain again, so
  ignore keys the component injects itself.
- **Read a key binding.** Use `parseKey()` for `accept` and `parseSequence()` for
  `send_sequence`. Compare key codes and modifiers, not `repr` strings.
- **Read the selected candidate's identity.**
  `context.segment.selectedCandidate` and `getCandidateAt(index)` return live
  candidate views with `genuine` and `with()`.
  `context.getSelectedCandidate()` returns only a plain copy, so use the view
  when a port needs learning identity or rewrites the original candidate. In an
  event callback, re-read the live view unless the hook must run before Rime
  advances the composition. Select hooks run after Rime's handler by default;
  use `{ order: "before" }` for pre-select work.
- **Move the menu selection after a rewrite.** Call
  `refreshNonConfirmedComposition()` and then `context.highlight(index)`. If the
  index is unchanged, `highlight()` returns `false` and fires `update`, not
  `select`; it is not the same as assigning the old `selected_index`.
- **Keep a sentence re-editable.** Set a segment's status back to `selected`
  before commit. `reopenPreviousSegment()` reopens only the trailing pending
  segment; it is not an undo-confirm operation.
- **Cut a partial commit inside a segment.** Use `composition.syllables` and
  `input.slice`. Syllable ranges are also JavaScript string indices.
- **Keep a split feature split.** One original module can become two components
  when key handling and selection rewriting have different entry-point
  permissions: `sample/js/partial_commit.js` handles Ctrl+digit while
  `sample/js/select_character.js` handles `[`/`]`. Treat the split as a
  deliberate design choice, not missing functionality.

### Dictionaries, files and text conversion

- **Read a native translator.** `engine.translator(name, { namespace })` provides
  lazy iteration through `iterate(input, segment?, limit?)` and a materialised
  snapshot through `query(input, segment?, limit?)` (1,000 candidates by
  default). A Lua translator loop that exits early or prefetches only a few
  candidates should use `iterate()`: each `next()` pulls one candidate, and
  breaking out of the loop or calling `return()` closes the native translation
  immediately. With `limit` omitted, iteration runs to exhaustion. Use `query()`
  for small result sets or when the script needs every candidate anyway. See the
  cases in [Performance and memory baseline](benchmark.md).
- **Handle proxy query coordinates.** When a port calls a native translator with
  a transformed or longer proxy input, `candidate.start` and `candidate.end`
  remain indices into `context.input` for Rime placement. Use
  `candidate.queryRange` with the query string to read the consumed code or fill
  characters, and compute any quality penalty before yielding
  `candidate.with({ quality })`; native quality counts the proxy input and is not
  adjusted automatically. `with()` preserves `queryRange`.
- **Convert text with OpenCC.** Open `opencc("t2s.json")` (or another OpenCC 1.0
  JSON config) once in `create()` and reuse the handle. Relative names resolve
  under the user directory, then the shared `opencc/` directory; an absolute path
  is used as given, and `.ini` or missing files throw. `convertText()` returns the
  original text when nothing changes, and `convertWord()` returns `null` when no
  whole-word entry matches. Catch the open error when the converter is optional;
  Lua ports often do the same for a missing config.
- **Read another schema or save a YAML file.** Use `schema(id)` for an
  independent snapshot of a deployed schema config, or `schema(".default")` for
  a top-level file such as `default.yaml`. It returns `null` when unavailable and
  never changes the engine. For a component-owned YAML file, open it with
  `configFile(file)` and call `save()` explicitly to write changes back with
  atomic replacement. Relative paths resolve only under `<userDataDir>/`;
  absolute paths are used as given. A missing file starts empty, and malformed
  existing YAML throws. Reopen the file after another writer changes it. Keep
  `getInstallationId()` for read-only `installation.yaml` lookups.
- **Evaluate calculator input without `eval`.** The plugin has no string
  evaluation API; use a bounded whitelist interpreter instead.
  `sample/js/calculator_translator.js` uses the safe JavaScript expression subset
  in `sample/js/utils/expression.js`. See
  [Safe JavaScript expressions](expression.md) for the grammar, limits and
  security rules; for another grammar, bring your own parser. Older calculator
  ports with a private recursive parser or the old `showPrefix` key should
  migrate to this evaluator and its snake_case `show_prefix` setting.
- **Keep learning deliberate.** Plain candidates created directly by JavaScript
  are not learned by Rime. Use `userDictionary().candidate(spec)` when Rime should
  learn a component-generated word and support native deletion and undo. To
  prohibit learning for an existing candidate, hide it from the menu instead of
  trying to cancel learning for one entry. Native learning also requires a memory
  component in the schema, and `private_mode` is still honoured.

### Persisting component data

Use `store(name)` for small JSON state. Ship static tables as schema dictionaries
or reverse files, and store learned words with `userDictionary()`. If the original
component used `LevelDb` only for its own records, such as a per-code pin list,
use `store()` for small data or `componentData(engine, { name, scope })` for
larger or file-oriented data. It cannot access Rime's user-dictionary database
and does not need to imitate the `.userdb` sync format.

The samples cover three storage sizes:

- `sample/js/user_pin.js` stores pins in one `store()` record shared by a
  processor, filter and translator. Keep the record small, because every change
  rewrites the whole file.
- `sample/js/sharded_pins.js` uses schema-scoped `componentData()` hash shards;
  both roles share a cache through `engine.shared`.
- `sample/js/input_stats.js` uses user-scoped `componentData()` shards by day and
  sums statistics across installations.

Read the current installation name with `getInstallationId()` instead of parsing
`installation.yaml` in JavaScript or using `userId`. It rereads the file on every
call and returns `null` when no id is available.

For concrete file patterns (distributed tables, binary caches, atomic
replacement, text-preserving YAML edits and synced user-dictionary records), see
[Files, static data and caches](files.md).

## Data and state

Four data kinds have different owners:

- Static schema data: `dictionary()`, `reverse()`, `reverseFile()`. Read-only and
  shared by all users.
- Learned data: `userDictionary()`. `learn()` and `forget()` write immediately
  and are not part of the current composition's native learning transaction;
  candidates produced by `userDictionary().candidate()` are learned and deleted
  by Rime's native memory in that transaction.
- Component state: `store()`. Small JSON values kept in memory and rewritten as
  one file on every change. It is neither the user dictionary nor a general
  `LevelDb` replacement.
- Component files: `componentData()`. Schema-scoped or user-scoped files under
  `js-data/`, with atomic replacement per file. They are not `.userdb` databases,
  not learned data, and not part of Rime's user-dictionary sync.

Choose between local files and synced data deliberately. `store()` and
`componentData()` stay on the current device. When records are word-like and
should follow the user through Rime sync, put them in a dedicated user
dictionary through `userDictionary()` (for example prediction history); Rime
owns the userdb format and merge rules, so design keys, codes and counts for
that merge instead of treating it as an arbitrary JSON store.

Do not put large static tables in `store` or the user dictionary. An auxiliary-code table with about 40,000 rows is typical: it fits comfortably
in a compact typed-array index, while a `Map` of code arrays uses much more
memory.
See [design notes](design.md) for the numbers and storage boundaries.

The original raw reads map as follows:

```text
Lua/Memory lookup       -> dictionary() or userDictionary()
Lua ReverseLookup       -> reverse() or reverseFile()
Lua Opencc              -> opencc()
Lua shared text table   -> static schema data, or a compact script index
Lua per-component state -> create() closure; store() for small JSON, componentData() for files
```

## Before treating a feature as missing

First check whether an existing API reaches the same result. Common alternatives:

| Apparent need | Current approach |
| --- | --- |
| Delete or suppress a dictionary entry | Hide it by yielding nothing from a filter; when a processor must hide it across sessions, store a mark in `store`. Real deletion remains a dictionary operation. |
| Test whether a candidate is learned | Check its `type` (`user_table`/`user_phrase`) unless the dictionary renames types. |
| Persist a small per-code list such as pins or counters | Store one small JSON record with `store(name)` shared by the components; see `sample/js/user_pin.js`. A `LevelDb` existing only for this is not exposed. |
| Persist larger component tables, exports or counter shards | Use `componentData(engine, { name, scope })` for relative-path text or binary files; schema and user scopes are available, writes are atomic, and it does not participate in userdb sync. |
| Move the selection after a filter reorders the menu | Call `refreshNonConfirmedComposition()` and then `context.highlight(index)`. |
| Observe or override composition mode | Wrap `ascii_composer` with `engine.processor()` and delegate when needed. |
| Condition the selector on input or copy `popping` | Use processor proxies over `selector` and `speller`; `schema.selectKeys` is writable. |
| Parse and inject keys for a context-dependent binding | Combine `parseKey()`, `parseSequence()`, `engine.processKey()` and `context` state; stock `key_binder` binds only unconditional keys. |

## Syllable boundaries

Rime's `Phrase` exposes syllable boundaries through `Spans`. The plugin converts
UTF-8 byte offsets to JavaScript string indices and returns copies:

```text
candidate.syllables      -> Array<{ start, end }> | null
composition.syllables    -> Array<{ start, end }>
```

Ranges are ordered half-open spans. `composition.syllables` merges selected
candidate boundaries and segment boundaries. Scripts never receive `Spans`,
`Phrase` or a single dictionary entry object; read-only metadata is available
through `candidate.kind`, `candidate.phrase` and `dictionary().decode(candidate)`.

## Not available by design

- Raw `DictEntry`, `Phrase`, `Language` or syllable `Code` handles. Lookups return
  copies, and phrase codes are readable only through
  `dictionary().decode(candidate)`.
- Raw `Memory`, `UserDb` or `LevelDb` access.
- Editing dictionary entries or cancelling learning for one candidate. Hide a
  candidate from the menu instead.
- Reading the content before an earlier filter's rewrite. Use `source` and the
  current output.
- A generic "move candidate to index n" API. Ordering rules differ by component;
  share a JavaScript helper instead.
- `eval`/`load`, explicit GC, async or debounced handlers.
- Cross-component event buses. Components can share `engine.shared` or subscribe
  to Rime context events.

The full capability boundaries and Windows limits are in the
[design notes](design.md) and [Windows ABI](windows-abi.md).
