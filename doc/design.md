# Design notes

English | [简体中文](design.zh-CN.md)

The public contract is in the [JavaScript component API](js-api.md). This page
records the main choices behind API v2 and their trade-offs.

## Expose component semantics

A schema can add four component types: translators, filters, processors and
segmentors. Everything exposed to scripts serves one of those four.

Scripts receive plain data, iterables, copies or views with a defined lifetime.
They never receive librime objects. There is no `Menu`, `Translation`, `Memory`, `UserDb`,
`LevelDb`, `Service`, `Session` or `Deployer`. Data access is through narrow
facades: `dictionary()`, `reverse()`, `reverseFile()`, `userDictionary()`,
`projection()`, `opencc()`, `store()`, `componentData()`, `schema()` and
`configFile()`.

The alternative is to mirror librime's class graph, as librime-lua does. That
would make librime's internal representation, ownership and ABI part of every
script and make upgrades much harder.

Filters receive an iterable of upstream candidates because a filter may need
lookahead and reordering as well as simple display edits. Tag filtering stays
in `tagsMatch(segment)` because Rime asks whether a filter applies before the
menu exists.

## State and data ownership

State has three places:

- module top level, shared by the whole process;
- the `create()` closure, private to one component instance;
- `engine.shared`, shared by components of one engine and dropped with the last
  component.

`engine.shared` has no prototype, is not persisted and is not shared across
engines.

Data also falls into four groups:

| Data | Owner and lifetime | API |
| --- | --- | --- |
| Static dictionary, reverse table | schema-owned, read-only, shared by users | `dictionary()`, `reverse()`, `reverseFile()` |
| User dictionary | user-owned, mutable, survives sync and restart | `userDictionary()` |
| Component store | component-owned, mutable, survives restart, not learning | `store()` |
| Component data directory | component-owned files, scoped to a schema or user, survives restart, not learning data and not part of Rime user-dictionary sync | `componentData()` |

OpenCC configs are read-only shared data like schema dictionaries. `opencc()`
resolves relative config names under the user then shared `opencc/` directories
and keeps librime's converter behind a handle; a file that exists but fails to
load follows librime's logging and no-op behavior instead of throwing on every
conversion.

Keeping these separate matters. Static data in the user dictionary would be
copied per user, included in backups and sync, and mixed with learned words.
`store` is for small state: it keeps all values in memory and rewrites one JSON
file on each change. Large JSON or text tables become expensive quickly; a
`Map` of 40,000 auxiliary-code entries can cost about `15 MB`, while a compact
typed-array index takes about `2 MB`. `LevelDb` is the user-dictionary backend,
not a general key-value store, so it is not exposed.

Component data directories give a component a bounded place for files, tables,
exports and counter shards without turning `.userdb` into a private database.
A `.userdb` file has Rime-owned metadata, merge rules and a place in
user-dictionary sync; putting opaque component state there would make it
indistinguishable from learned words and would tie its format to Rime's
internal `UserDbValue` layout. `componentData()` instead exposes only
relative-path file operations under
`js-data/schema/<schemaId>/<name>/` or `js-data/user/<name>/`, with atomic
replacement and no automatic sync. Synchronization, if a component ever needs
it, is a separate protocol layered on its own files rather than a side effect
of storage. Concurrency is per-file; cross-file transactions and locks are not
promised.

## Module identity and config

A schema declares `<class>@<specifier>`, with an optional second `@` for an
instance alias. A bare name searches the current schema directory first, then
the shared schema directory, then the flat `js/` directories. An explicit path
is resolved from the js root and has no schema scope.

Resolution produces:

- **module identity `name`**, used for logs and the default candidate `type`;
- **config namespace `namespace`**, the alias or the identity.

Schema scope belongs to the identity, so two schemas with files of the same
short name do not read each other's settings. Two aliases can isolate config
for two instances of one module while sharing its top-level state.

Put a user override at the same scope as the file it replaces so its identity
and config keys stay unchanged. A flat file is a deliberate global component,
not a shadow of a schema file. An explicit path can reach another schema's
directory, but that couples the two schemas; a path escaping the search root
keeps only its basename because the full path cannot be a config key.

The module cache is keyed by canonical path. Two specifiers for one file share
one module instance; two schema-local copies are different files and different
instances.

## Candidate identity

Rime learns from a selected candidate only if it can unwrap it to the original
candidate type. Rebuilding a candidate from copied fields loses that identity
and silently stops learning.

A component that produces words itself does not hand-build a `Phrase`: it calls
`userDictionary().candidate(spec)` or `dictionary().candidate(spec)`, and the
host constructs a native phrase bound to that dictionary's language. The
output is opaque, so scripts depend on the semantic operation rather than
`Memory`, `Language` or `UserEntry`, while Rime's native memory can still
learn, delete and transact on the candidate. The dictionary form shares the
same builder and field validation; its phrase language follows the same
resolution Rime's `Memory` uses (`user_dict` when user dictionary learning is
enabled, otherwise the dictionary's language component).

API v2 therefore returns a **view** over Rime's candidate. `with({...})` creates
a new view with the same identity and overrides `text`, `comment`, `type`,
`preedit`, `quality`, `start` or `end`. A range override changes where Rime
places the outer shadow when sorting, closing segments and committing, while
the genuine candidate underneath keeps its original range and remains what Rime
learns and deletes. This covers components that query a shorter input but need
a candidate to span the whole segment, including an auxiliary code.

`type` is a behaviour label that can be changed; `source` keeps the original
type. `genuine` returns the candidate under any filter shadow. A plain object
or JSON round trip has no provenance and becomes a new, non-learned candidate.
Views are valid only for their call (or their candidate stream), so stale use
throws instead of reading freed state.

Read-only metadata stays semantic: components never receive raw librime objects.
`candidate.kind` reports the concrete native candidate class separately from the
behaviour label `type`; `candidate.phrase` exposes a frozen `{ language, weight,
commitCount }` summary only when the genuine candidate is a native `Phrase`
(including `Sentence`); a filter shadow reports `null`. Static and user
dictionary lookup entries add `spellings` and `commitCount`, and
`dictionary().decode(candidate)` returns the genuine phrase's syllables as a
fresh array. These are copies, not handles into `DictEntry`, `Code`, `Language`
or `Phrase`. Scoring internals such as `remainingCodeLength` stay out of the
contract until a concrete port needs them; the raw phrase code is reachable
only through `decode()`. `DictEntry::weight` is exposed as `phrase.weight` and
dictionary lookup `weight`, separate from candidate `quality`, because Lua
components use it for phrase quality and ordering.

A candidate from a native translator query also carries `queryRange`, the
half-open span in the query input that produced it. It is provenance rather
than presentation: `with()` and `genuine` preserve it, `start` and `end` stay in
`context.input` for Rime placement, and `toJSON()` stays plain data.

`type` is neither object identity nor a C++ class tag. Built-in components
interpret it: `speller` and `single_char_filter` single out `table` and
`user_table`; `simplifier` skips `excluded_types`; `table_translator` builds
phrases from `table`, `user_table` and `sentence`; `punctuator` handles
`punct`; `commit_history` merges adjacent entries with the same type. A
`Phrase` may be `table` or `phrase`, a `Sentence` is `sentence`, and a shadow
candidate keeps whatever type its creator assigned. Relabelling is valid when
the new behaviour is intentional.

## Config, context and events

Config is read and written as JavaScript values, not config-node handles.
Lists use Rime's `@0` paths, while `get()` also accepts a bare integer. Writes
to schema and engine configs change the loaded config in memory only;
deployment and reload remain Rime's job.

`schema(id)` reads through Rime's deployed config lookup and returns an
independent snapshot, or `null` when unavailable. Dot-prefixed ids read
top-level configs, so components can inspect `default.yaml` without a live
`Schema` pointer or changing Rime's cache. The snapshot is deep-copied because
the component config cache is shared; mutating the snapshot must not affect
the engine, and later deployments or schema switches must not change an old
snapshot. `schema(id)` and `schema.config` are read-only snapshots except for
their local `selectKeys`, which is useful for matching a schema's selector
configuration without exposing `Schema` construction.

`configFile(file)` handles a component-owned YAML file as a `ConfigFile` with
all `Config` methods plus explicit `save()`. Relative paths resolve only under
`<userDataDir>/`, absolute paths are used as given, and the shared data
directory is not searched. A missing file starts as an empty config while
malformed existing YAML throws. Saving is explicit, uses a temporary file and
rename, and does not reload other handles; keeping it separate from `Config`
means Rime-managed configs still cannot be written back accidentally. This is
also why `getInstallationId()` remains the narrow read-only helper for
`installation.yaml`: reading the current installation id should neither create
nor save a file.

`context.segment` is a writable view, and `context.composition` is a read-only
view of the segmentation with syllable boundaries as plain ranges. The current
segment is a view rather than a direct pointer because Rime may move the
underlying segment. Composition actions are grouped by side effect:

- reads and actions that do not recompose;
- input edits and option changes that may start a new round;
- synchronous refreshes allowed only from a processor or option/property
  callback;
- input rewrites allowed after Rime has handled a selection;
- remaining processor-only actions.

Event subscriptions belong to the component and are dropped when it is
destroyed. A subscription can run before or after Rime's own handler; the
`after` phase of `select` is a safe boundary for rewriting input, while the
`before` phase and nested `update` callbacks are not. A throwing callback is
logged and swallowed so it cannot unwind into Rime. The `update` callback runs
during composition and may re-enter.

A component requests empty-input candidates by calling
`context.showOnEmpty(tags?)` from a `commit` callback. Rime has no empty-input
segment or menu API: without a zero-length segment, translators do not run and
the frontend has no menu to show. The host owns the reserved `placeholder` tag,
the update timing and the segment shape, so scripts never mutate `Composition`
or rely on notifier groups. Each request applies once, only if the input is
still empty on the next update; repeated calls merge their tags. No rime
counterpart exists, so this is a plugin-specific semantic API, named for showing
candidates on empty input rather than for the placeholder mechanism.

## Keys are parsed by Rime

Key names belong to Rime's key table, not to a JavaScript parser. Comparing
`repr` strings breaks when a schema spelling is not canonical: a backtick comes
back as `grave`. `parseKey()` uses Rime's parser so scripts can compare
`keycode` and `modifier`. `parseSequence()` handles bare characters, braced
names and modifiers; splitting multi-character names into letters is not
equivalent.

## Platform and trust boundaries

Scripts are trusted. quickjs-ng's `std` and `os` are available; there is no
sandbox. A script can write files with `std.writeFile`, run processes with
`std.popen` and, on Unix, call `os.exec` or remove files with `os.remove`.
Schema and engine config writes stay in memory for lifecycle reasons;
`configFile()` makes writes explicit through `save()`. File access itself is
not forbidden.

On Windows, a separate DLL or test linking plugin objects against `rime.lib`
can use only exported librime symbols. Merged builds have no such boundary.
The rule for new APIs is simple: do not depend on an unexported symbol; add a
small adapter using public headers or export it upstream first. Details and
current compatibility are in [Windows ABI](windows-abi.md).

When adding an API, ask:

1. Does one of the four component types need it?
2. Is it a semantic or an internal representation? Expose the semantic.
3. Can a script hold it past its component's lifetime? Copy it or use a lease.
4. Would writes bypass notifications, segmentation or learning? Expose an
   operation instead of a field.
5. Does it need an unexported symbol? Do not bind it directly.

New names are reviewed through the API surface tests. A minor release does not
remove names directly; deprecated names remain for one minor first.

## Requests intentionally left out

| Request | Decision |
| --- | --- |
| Writable `candidate.genuine` | use `with()`; do not mutate another filter's output |
| Raw `Memory`, `UserDb`, `LevelDb` | use the dictionary, reverse and user-dictionary facades; use `componentData()` for component-private files |
| Generic component factory | only typed processor and translator proxies |
| `Spans` or `Phrase` objects | expose plain syllable ranges, `kind` and read-only phrase metadata instead |
| `eval` / `load` | calculators should parse input; see [Safe JavaScript expressions](expression.md) for a bounded whitelist interpreter sample |
| `collectgarbage` | JavaScript manages its own heap |
| Rewriting committed text | use segment status and supported reopening actions |
| Generic candidate deletion | suppress by not yielding; real deletion is a dictionary operation |
| Per-candidate cancellation of learning | requires the dictionary layer; hide the candidate instead |
| Async handlers | translators answer synchronously by design |

## Known limitations

- Pinyin readings are available only through `comment` or `preedit`; the
  corrector scrapes the display comment, which depends on spelling-hint
  settings.
- Undoing a confirmation is done by setting a segment back to `selected` before
  commit. `reopenPreviousSegment()` reopens pending input, not a confirmation.
- Partial commits inside a segment use `composition.syllables` and
  `input.slice`.
- Explicit `userDictionary().learn()` and `forget()` writes are immediate and
  are not the current composition's native learning transaction; only a
  candidate yielded from `userDictionary().candidate()` joins that transaction.
- A filter sees the previous filter's output, not the original dictionary
  candidate; filter order is part of the schema design.
