# Design notes

English | [简体中文](design.zh-CN.md)

The public contract is in the [JavaScript component API](js-api.md). This page
records why API v2 has this shape, what it leaves out and what each choice
costs. Porting evidence and corpus counts are in
[Porting existing components](porting.md).

## Expose component semantics, not librime's object graph

A schema can inject four component types:

| Entry point | Handler | Job |
| --- | --- | --- |
| translator | `translate(input, segment)` | produce candidates |
| filter | `filter(translation)` and optional `tagsMatch(segment)` | rewrite candidates |
| processor | `process(key)` | handle a key |
| segmentor | `segment(segmentation)` | recognise segments |

Everything a script can reach serves one of those four. Scripts receive plain
data, iterables or narrowly scoped views, not librime objects.

`Menu`, `Translation`, candidate subclasses, `Memory`, `UserDb`, `LevelDb`, and
the `Service`/`Session`/`Deployer` group are absent. `dictionary()`, `reverse()`,
`reverseFile()`, `userDictionary()`, `projection()` and `store()` expose narrow
facades for lookup, learning, text transforms and component state rather than
handles on those classes.

Mirroring librime's class graph, as librime-lua does, would make librime's
internal representation part of the script contract. Ownership, lifetime and
ABI would then constrain every upgrade.

Two smaller choices follow from the same corpus:

- Filters receive the upstream translation and yield candidates because four
  ordering filters need lookahead while two display filters do not; an iterable
  covers both. `tagsMatch(segment)` stays separate because rime calls
  `Filter::AppliesToSegment` before the menu exists, and 9 of 15 sbsrf filters
  are tag-scoped.
- The factory closure is the component's scope. In the corpus, 31 files keep
  mutable state on a module-level table and 23 write it in `init` and read it in
  `func`. A Lua module is shared by every engine in the process, so two schemas
  using the same filter can interfere. Module top-level state remains
  process-wide here too, but per-component state belongs in `create()`, and
  state shared by one engine's components belongs in `engine.shared`.

## State has three owners

| Location | Lifetime | Use |
| --- | --- | --- |
| Module top level | whole process | state deliberately shared by every instance |
| `create()` closure | one component instance | caches, parsed config, component records |
| `engine.shared` | until the last component of that engine is destroyed | state shared by components of one engine |

`engine.shared` has no prototype, is not persisted and is not shared with
another engine.

## Three data kinds have different paths

| Kind | Examples | Owner and lifetime | API |
| --- | --- | --- | --- |
| Static dictionary | schema `prism`, `packs`, reverse tables | schema-owned; read-only, shared by users, rebuilt on deploy | `dictionary()`, `reverse()`, `reverseFile()` |
| User dictionary | learned words, frequencies, custom phrases | user-owned; mutable, per-user, survives restarts and sync | `userDictionary()` |
| Component store | counters, last-used values, de-dupe sets | component-owned; mutable, survives restarts, not learning | `store()` |

Static data never goes into the user dictionary. Doing so would copy it per
user, write it on first run, include it in backup and sync, and mix it with
learned words.

The rime-frost auxiliary-code table is the reference case: 40,502 `char=code`
rows shipped with the schema and never modified at runtime. The sample reads it
lazily and builds a sorted code-point index using two typed arrays plus one
packed string. That keeps resident memory near `2 MB`, with a build peak near
`6 MB`, instead of about `15 MB` for a `Map` of code arrays.

The source-file size also does not predict the JavaScript heap cost. A
`298 KiB` text file loaded with `std.loadFile` and expanded into a `Map` of
40,000 entries can cost about `15 MB`. File-backed schema dictionaries and
reverse tables avoid that JavaScript heap cost.

`store` reads the whole JSON file into a C++ map of serialised values, and
`entries()` parses the map back into JavaScript. Every change rewrites the file.
It suits state measured in rows, not megabytes.

`LevelDb` is the backend `UserDb` selects through `db_class`/`db_type`. It
carries user-dictionary metadata, recovery and transactions, has no
`RIME_DLL` export, and is not a general key-value store, so the script surface
stops at `userDictionary()`.

## Schema scope and config isolation

A schema declares `<class>@<specifier>`, with an optional second `@` for an
instance alias.

A bare name searches user schema, shared schema, user flat directory, then
shared flat directory. A user override belongs at the same scope as the file it
replaces so identity and config keys stay the same. A flat file is a deliberate
global component, not a shadow of a schema file.

Resolution produces two names:

- **Module identity `name`**: the resolved path relative to the js root. It is
  the log label and default candidate `type`.
- **Config namespace `namespace`**: the instance alias, or the identity when no
  alias is given.

Schema scope enters the module identity by default, so two schemas shipping a
file with the same short name do not read each other's settings. Two instances
of one module can use two aliases and read separate config while sharing
top-level module state.

An explicit path can reach another schema's directory, but that couples the two
schemas and is meant for a family released together. A path escaping the search
root keeps only the file name because the full path cannot be a config key.

The module cache is keyed by canonical path. Two specifiers for one file share
one module instance; two schema-local copies are different files and different
instances.

ES modules replace `require`. Relative imports resolve against the importing
file, so one shared helper file is practical. Lua's dotted module names,
leading `*`, and `*T`/`*F`/`*P` suffixes do not carry over.

## Candidate identity keeps learning working

Rime decides whether a selected candidate is learnable with:

```cpp
auto phrase = As<Phrase>(Candidate::GetGenuineCandidate(selected));
bool recognized = Language::intelligible(phrase, this);
```

A filter that reads fields and builds a new `SimpleCandidate` fails this check.
That is what API v1 did: every handled value became a new `SimpleCandidate`, so
learning silently stopped.

API v2 hands back a **view** that points at rime's candidate and exposes fields
as prototype getters. `candidate.with({...})` creates a new view with the same
identity.

This follows how JavaScript treats host objects. Spreading a `Date`, `Map` or
DOM node does not preserve the host object; a method is used for a modified
copy. Spreading a candidate view yields a plain object without `text` and fails
with a message naming `with()`.

`with()` can change `text`, `comment`, `type`, `preedit` and `quality`:

- `start` and `end` locate the candidate in the origin segment and learning
  keys off them. Changing them is retranslation, not filtering; yield a new
  candidate when a new span is needed.
- `quality` is a rank, not a location, so a filter may adjust it while keeping
  the dictionary entry.
- `type` is a behaviour label and is writable. `source` keeps the original
  type.
- `genuine` returns the candidate under any shadow and is read-only. A filter
  returns `candidate.with(...)` instead of writing through another filter's
  output.

`type` is not object identity and not a C++ class tag. Built-in components read
it for different purposes:

| Component | How it reads `type` |
| --- | --- |
| `speller` | auto-select only for `table` / `user_table` |
| `single_char_filter` | reorder only those two |
| `simplifier` | skip types in `excluded_types` |
| `table_translator` | build phrases from `table`, `user_table`, `sentence` |
| `punctuator` | punctuation only for `"punct"` |
| `contextual_translation` | group by consecutive `type` |
| `schema_list_translator` | `unfold`, `switch` |
| `commit_history` | merge adjacent same-`type` records |

A `Phrase` can be `"table"` or `"phrase"`, a `Sentence` is fixed at
`"sentence"`, and a `ShadowCandidate` carries whatever its creator chose. A
script may legitimately relabel a candidate. Identity is the object, not the
label.

A candidate created by a script is a plain string or object and is not learned.
`getSelectedCandidate()` also returns plain data because it cannot be yielded
back and does not need a live view.

## Config exposes values, not nodes

`get(path)` returns a JavaScript value; `set(path, value)` accepts the same
shapes. Lists become arrays and maps become objects recursively. Typed getters
remain for exact reads. There are no `ConfigItem` handles, so a script cannot
hold a node across a reload.

List entries use Rime's `@0` spelling. `get()` also accepts a bare integer
because that is what a script author writes when reading an array. Both name
the same node.

Maps are enumerated through the C API's `config_begin_map`, `config_next` and
`config_end`. Shared builds do not export `ConfigMap::begin`/`end`, while the C
API walks the same tree inside `rime.dll`, so Windows links.

Writes change the loaded config in memory. Writing it back to disk is absent
because deployment, includes and reload have no defined order from a
component's point of view.

## Composition actions are grouped by effect

`Context` is fully exported, so binding it costs little on any platform. API v2
omits what cannot be owned: `setComposition`, `menu` and the notifier
accessors. The whole composition is a read-only view.

| Group | Actions | Why |
| --- | --- | --- |
| No recompose | `select`, `deleteCandidate`, `confirmCurrentSelection`, `deleteCurrentSelection`, `beginEditing`, `clearTransientOptions` | fire select/delete signals, or no signal |
| May recompose | `pushInput`, `popInput`, `deleteInput`, `clear`, `highlight`, `setOption`, `setProperty` | fire update and may start a new round |
| Processor or option/property callback | `refreshNonConfirmedComposition`, `clearNonConfirmedComposition` | recompose synchronously; refused while a translator, filter or segmentor walks the current round |
| Processor only | `setCaretPos`, `setInput`, `clearPreviousSegment`, `reopenPreviousSegment`, `reopenPreviousSelection`, `abortComposition` | remaining update actions not needed elsewhere by the corpus |

An `update` callback runs inside `Compose` and is not an allowed refresh
boundary. An option or property callback may refresh once at the end, as
Wanxiang's `charset_filter` does.

`context.composition` exposes `segments`, `back`, `empty`, the current range and
`syllables`, but no replacement or menu internals. `syllables` is a plain array
of half-open ranges, the union of selected candidate boundaries and segment
bounds; `Spans` and `Phrase` stay on the host side.

The current segment is `context.segment`, a writable view rather than
`Composition::back()`, which returns a pointer into a vector rime may
reallocate. A view is valid for its call and expired use throws.

## Events and handles have explicit lifetimes

Rime's notifiers are `boost::signals2` signals. API v2 exposes
`on(name, callback)`, returning a subscription with `off()`.

- A subscription is dropped when the component is destroyed.
- A throwing callback is logged and swallowed; it must not unwind Rime's C++
  stack.
- An `update` callback runs during `Compose` and may be re-entrant.
- There is no `Connection` and no subscription outside a component.

API v1's `WrapBorrowed` relied on a documentation promise not to store objects.
API v2 adds a validity flag cleared when the owner is destroyed, so a later call
throws instead of reading freed memory.

JavaScript calls are serialised by the host. A nested call is safe because the
runtime uses a recursive mutex and sets the deadline only at the outermost
entry.

## Keys are parsed by rime

A schema writes keys in Rime's names such as `space`, `Control+j` and a
backtick. Copying that table into JavaScript would duplicate rime's data, and
comparing `repr` fails when the schema spelling is not canonical: the backtick
comes back as `grave`.

`parseKey()` uses Rime's key table, and scripts compare `keycode` and
`modifier`. `parseSequence()` uses Rime's `KeySequence` parser, covering bare
characters, braced names and modifiers. An early port split multi-character
names into letters; reusing the parser avoids that class of bug.

## Windows has two boundaries

There is a script-to-plugin contract in `js-api.md`, and a plugin-to-librime
symbol boundary.

On Windows, `rime.dll` exports only `RIME_DLL`-marked symbols and inline members
of marked classes. A merged build has no boundary; a separate plugin DLL or a
test linking plugin objects against `rime.lib` crosses it. `TagMatching`, the
`ConfigMap` iterator, `Composition` helpers and `Menu` are unexported.

The rule is: do not expose an API that needs an unexported symbol. Add an
adapter over public headers or export it upstream first.

A gear header is acceptable when it uses only inline members and exported
symbols. `compat/spans.cc` includes `rime/gear/translator_commons.h`, but
`Phrase::spans()` and `Spans::vertices()` are inline and the only symbol it
needs, `Candidate::GetGenuineCandidate`, is exported.

The plugin avoids the other gaps rather than depending on them: it reads
`<name>/tags` itself, walks config lists by index, enumerates maps through the C
API and writes config with the exported `SetItem`. Measured gaps and workarounds
are in [Windows ABI](windows-abi.md).

## Components are trusted code

Version 1 registers quickjs-ng's `std` and `os`, so a script can call
`std.writeFile`, `std.popen`, `os.remove` and, on Unix, `os.exec`. A sandbox
would first have to replace those modules and constrain module resolution;
permission checks on an open runtime add little.

The API is judged on stability, correctness, lifetime and ABI, not sandboxing.
Config writes are absent because deployment and reload have no defined
semantics, not because scripts cannot be trusted with files.

## How exposure decisions are made

Ask these in order; the first failing answer decides:

| # | Question | If no |
| --- | --- | --- |
| 1 | Does one of the four entry points need it? | Not exposed |
| 2 | Is it a semantic or a representation? | Wrap the semantic; do not expose the C++ type |
| 3 | Can a script hold it past the component lifetime? | Copy the value or hand out a lease |
| 4 | Would writing it bypass an invariant for notifications, segmentation or learning? | Expose operations, not fields |
| 5 | Does it need an unexported symbol or internal header? | Do not bind it; add an adapter |

Question 2 matters most. "This candidate came from the table dictionary, so
committing it can teach the user dictionary" is a semantic. `Phrase`,
`DictEntry`, `Spans` and `ShadowCandidate` are representations.

Breadth is cheaper than ownership:

| Kind | Cost to add | Why |
| --- | --- | --- |
| Pass-through returning a scalar, string, copy or plain object | low | no new type or lifetime |
| New object type a script may hold | high | its shape and lifetime become contract |
| Subscription | high | needs unsubscribe and destruction behaviour |
| Live reference with no owner or invalidation | unacceptable | cannot prevent stale access |

A new name edits a surface test; a new shape or lifetime needs a revision of
these notes. A minor release does not remove names directly; a name that has to
go is deprecated for one minor first.

Other plugins point the same way: librime's gears are thin interfaces, with
native `Memory`, `TranslatorOptions`, `Poet` and `UnityTableEncoder` composed
per gear; `librime-octagram` keeps heavy work native and passes config values;
`librime-predict` shares engine state and context events between a processor
and a translator, not a bare `Engine`. librime-lua's 40+ types, live container
references and ownership transfer are the counter-example.

## Rejected requests

| Request | Why not |
| --- | --- |
| A write-through `candidate.genuine` | the view already exposes read-only `genuine` and `source`; writing into an earlier filter's candidate would alias its output. Use `candidate.with(...)` |
| `Memory`, `UserDb`, `LevelDb` | dictionary-layer implementation; `Memory` and `LevelDb` have no `RIME_DLL`, and `LevelDb` has no stable ABI. `dictionary`, `reverse` and `userDictionary` cover explicit names, namespace config and reverse lookup. Native selection learning still needs a plugin-side adapter |
| A generic component factory | the script would be assembling the engine. Only typed `engine.processor(name, { namespace })` and `engine.translator(name, { namespace })` proxies are supported |
| `Spans` or `Phrase` objects, or `composition:spans()` returning them | the data is now `candidate.syllables` and `composition.syllables`, plain arrays of half-open ranges |
| `eval` / `load` | input as code. `sample/js/calculator_translator.js` parses instead |
| `collectgarbage` | the script does not own the heap; collection is automatic |
| Rewriting already committed text or a confirm-history API | components should not rewrite committed text; `setStatus("selected")` and `reopenPreviousSegment()` cover supported cases |
| A generic "move candidate to index n" | ordering filters have different rules; a helper belongs in a JavaScript library |
| A candidate deletion API | suppression is a filter that yields nothing; real deletion is a dictionary operation |
| Per-candidate cancellation of learning | needs the dictionary layer; hiding from the menu is the supported answer |

## Accepted limitations

- **Candidate spelling.** Only `preedit` and `comment` are readable. `corrector`
  extracts pinyin from a comment such as `［gei yu］`, relying on
  `translator/spelling_hints`. This is fragile if display mode changes, but the
  alternative is exposing dictionary entries.
- **Undoing confirmation.** There is no unconfirm.
  `reopenPreviousSegment()` reopens the trailing zero-length segment rime keeps
  for pending input. A processor writes `segment.setStatus("selected")`
  instead.
- **Partial commit inside a segment.** Use `composition.syllables` and
  `input.slice`; a segment boundary alone is not enough when the cut falls
  inside a segment.
- **Learning.** `userDictionary()` can query and update the user dictionary
  explicitly, but it is not the current composition's native learning
  transaction. Native learning from the current selection still needs a
  plugin-side memory adapter.
- **Filter order.** A filter sees the previous filter's output, not the
  dictionary's. Schema order is the tool.

## Changes from API v1

- Filters that yield upstream candidates back preserve identity, so native
  learning resumes. Upstream input supports lookahead and replay; on error, both
  consumed and unconsumed candidates are replayed.
- `{ ...candidate, comment }` becomes `candidate.with({ comment })`; the old
  form fails loudly and names the fix.
- `type` keeps its meaning; `source` is added beside it.
- `store` holds JSON values instead of strings and gains `keys()`;
  `entries()` returns parsed values in a prototype-less object.
  `set(key, undefined)` no longer deletes; `delete(key)` is the only removal.
- `engine.shared` lives until the engine's last component is destroyed, has no
  prototype and is not shared between engines.
- `processKey` injects a synthetic key and does not record it in commit
  history; no shipped sample uses it.
- New `Context` reads and actions, `pageDownCycle`, nested config reads, events,
  `userDictionary`, `projection`, `reverseFile` and runtime metadata are
  additions only.
- `apiVersion` is the contract revision (`2`), independent of the package
  version.
- `create({ name })` receives the resolved identity, not the raw specifier.
- `create({ name, namespace })` receives the instance alias from the second
  `@`, which becomes the config section.
- A malformed `RIME_JS_*` value is ignored with a warning.

Sandboxing, async handlers, `js_formatter`, `js_grammar`, raw `Memory`, `UserDb`,
`LevelDb`, cross-component event buses, and APIs needing unexported librime
symbols remain out of scope.

Of the 57 registered components in rime-ice, sbsrf and Wanxiang, 47 are product
components, 7 work around a host gap and 3 are packaging or logging; 39 can be
expressed with this API. See [Porting existing components](porting.md).
