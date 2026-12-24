# Design notes

Status: implemented. [`doc/js-api.md`](js-api.md) is the contract a script sees;
this document records why the API has this shape, what it deliberately leaves
out, and what each choice costs. [`doc/porting.md`](porting.md) holds the
component evidence behind the choices.

## What a component is

A component is one of four entry points a schema can inject:

| Entry point | Handler | Job |
| --- | --- | --- |
| translator | `translate(input, segment)` | produce candidates |
| filter | `filter(translation)` and optional `tagsMatch(segment)` | rewrite candidates |
| processor | `process(key)` | handle a key |
| segmentor | `segment(segmentation)` | recognise segments |

Everything a script can reach must serve one of them. The current API keeps the
shape version 1 already had:

- scripts get plain data and iterables, never a librime object;
- config is read through string paths, not `ConfigItem` handles;
- `Menu`, `Translation`, candidate subclasses, `Memory`, `UserDb`, `LevelDb` and
  the `Service`/`Session`/`Deployer` group are absent; `dictionary(name)`,
  `dictionary(engine, { namespace })`, `reverse(name)`, `userDictionary(name)`,
  `userDictionary(engine, { namespace })`, `projection(rules)` and `store(name)`
  are narrow facades for lookups, learning and text transforms, not handles on
  those classes;
- a candidate is an output specification, so a script never constructs one.

The alternative — mirroring librime's class graph, as librime-lua does — would
make librime's internal representation part of the script contract. The rest of
this document explains the boundary that follows from that decision.

Two smaller choices follow from the same corpus:

- A filter receives the upstream translation and yields candidates, because
  four ordering filters need lookahead while two display filters do not; an
  iterable covers both. `tagsMatch(segment)` stays separate because rime asks
  `Filter::AppliesToSegment` before the menu exists, and 9 of 15 sbsrf filters
  are tag-scoped.
- The factory closure is the component's scope. 31 corpus files keep mutable
  state on a module-level table and 23 write it in `init` and read it in
  `func`; one Lua module is shared by every engine in the process, so two
  schemas with the same filter interfere. Module top-level state remains
  process-wide here too, but the documented place for per-component state is
  the closure, and for state one engine's components share it is
  `engine.shared`.

## Data and lifetime

A component reads three kinds of data. The kind decides the path, not the size:

| Kind | Examples | Owner and lifetime | Path in this API |
| --- | --- | --- | --- |
| Static dictionary | a schema's `prism` and `packs`, reverse tables | the schema; read-only, shared by every user, rebuilt on deploy | `dictionary()`, `reverse()`, `reverseFile()` |
| User dictionary | learned words and frequencies, custom phrases | the user; mutable, per user, survives restarts and sync | `userDictionary()` over rime's `UserDb` |
| Component store | counters, last-used values, de-dupe sets | the component; mutable, survives restarts, not learning | `store()` |

Static data never goes into the user dictionary. It would be copied per user,
written on first run, included in backup and sync, and mixed with learned
words. The rime-frost auxiliary-code table is the reference: 40,502
`char=code` rows, shipped with the schema, identical for every user, and never
written at runtime. The sample reads it lazily and sorts it into a code-point
index: two typed arrays plus one packed string. That keeps the loaded table at
about 2 MB resident, peaking near 6 MB while it is built, instead of the ~15 MB
a `Map` of code arrays costs. It still needs no host API.

`store` is not a large-table mechanism. It reads the whole JSON file into a
C++ map of serialised values and `entries()` parses the map back to JavaScript,
so using it for a dictionary recreates the heap cost and adds an eager read. It
is for state measured in rows, not megabytes.

`LevelDb` is the backend `UserDb` selects through `db_class`/`db_type`, not a
general key-value store. It carries metadata, recovery and transactions for a
user dictionary, it is not `RIME_DLL`-exported, and the script surface stops at
`userDictionary()`. Exposing the backend would hand a script a storage engine
with no stable ABI and no use outside learning.

On mobile the distinction matters. A large static table belongs in the schema
as a dictionary or reverse table, which rime keeps file-backed and read-only.
A JavaScript `Map`, or a text file copied in with `std.loadFile`, lives on the
JavaScript heap and cannot be reclaimed. A 298 KiB text file is not 298 KiB of
heap: a `Map` of 40,000 entries costs about 15 MB, while the typed-array index
keeps it near 2 MB. The file size alone does not decide the representation; a
table measured in megabytes still belongs in the schema, not in a script.

## Naming

A schema names a component as `<class>@<specifier>`, with an optional second
`@` for an instance alias. The schema file supplies the scope; the specifier
does not repeat it:

- **resolution**: a bare name is looked up under
  `js/<schema id>/` first, then flat; an explicit path is resolved from the js
  root and is never schema-scoped.
- the **identity** is the resolved path relative to the js root. It is `name`
  in `create({ name })`, the default `type` and the log label.
- the **namespace** is the explicit alias, or the identity when there is none.
  It is `namespace` in `create({ namespace })` and the config section.

The search order is scope-major: user schema, shared schema, user flat, shared
flat. A user override belongs at the same scope as the file it replaces, so its
identity and config keys stay the same. A flat file is a deliberately global
component, not a shadow of a schema file. An explicit path can reach another
schema's directory, but that couples the two schemas and is meant for a family
released together.

An explicit alias follows rime exactly: it overrides the config namespace and
is global. Without one, the schema-scoped identity is the default, so two
schemas that ship a file with the same short name do not read each other's
settings. Two instances of one module use two aliases and get two config
sections while sharing the module and its top-level state.

`/` separates path segments, `@` separates the module from an instance alias,
and a dot is part of a file name. Lua's dotted `require` names, `*` tables and
leading `*` are not carried over; a leading `*` must be removed when porting.
The full rules are in [`doc/js-api.md`](js-api.md#loading-a-component).

Paths that escape the search root keep only the file name, because they cannot
be spelled as a config key. The module cache is keyed by the canonical path, so
two specifiers that reach one file share one module instance; two schema-local
copies are distinct files and distinct module instances.

ES modules replace `require`. `key_binder` is independently implemented in both
sbsrf and Wanxiang, and helper libraries are copied between projects; relative
imports inside a module make one shared file practical. The cost is one more
rule: an import resolves against the importing file.

## The Windows boundary

There are two boundaries, not one:

- **script to plugin** is the contract in `js-api.md`;
- **plugin to librime** is the set of symbols the plugin may link against.

On Windows, `rime.dll` exports only symbols marked `RIME_DLL`, plus inline
members of classes marked `RIME_DLL`. A merged build compiles plugin objects
into `rime.dll`, so no boundary exists. A separate plugin DLL, or a test that
links the plugin's objects against `rime.lib`, does cross it. `TagMatching`, the
`ConfigMap` iterator, `Composition` helpers and `Menu` are not exported, so an
API that needs them cannot work in both build modes.

The rule is therefore:

> An API that needs an unexported symbol is not a supported entry. Add an
> adapter on public headers, or export it upstream first.

A gear header is acceptable when the code only uses inline members and exported
symbols. Syllable spans are that case: `compat/spans.cc` includes
`rime/gear/translator_commons.h`, but `Phrase::spans()` and `Spans::vertices()`
are header-inline and the only symbol it needs,
`Candidate::GetGenuineCandidate`, is exported, so the symbol check passes in
both build modes.

librime-lua breaks this rule in `LuaFilter : Filter, TagMatching`,
`LTableTranslator : TableTranslator` and `LuaMemory : Memory`. This plugin
instead reads `<name>/tags` itself, walks config lists by index, enumerates maps
through the C API, and writes config through the exported `SetItem`. The
measured symbol gaps and the workarounds are in
[`doc/windows-abi.md`](windows-abi.md).

## Trust model

A component is trusted code. Version 1 registers quickjs-ng's `std` and `os`, so
a script can call `std.writeFile`, `std.popen`, `os.remove` and, on Unix,
`os.exec`. A sandbox would first have to replace those modules and constrain
module resolution; permission checks on an open runtime buy nothing.

The API is therefore judged on stability, correctness, lifetime and ABI, not on
sandboxing. Config writing is absent because it has no defined deploy or reload
semantics, not because a script cannot be trusted with files.

## Choosing what to expose

The boundary follows capability ownership, not a minimal surface. Rime owns the
facts that exist only in the engine: the composition and its segments, candidate
identity and learning, the config tree, dictionaries and the user database, key
syntax, spelling algebra, native gears, the component store and syllable spans.
Those are exposed as JavaScript values, live views with a lease, generators or
plain objects, never as the C++ types behind them.

JavaScript owns work that is a pure function of those values or of the script's
own data: ordering and suppression, text and comment rewriting, date and lunar
arithmetic, random identifiers, number conversion, expression parsing, table
indexing and per-component state. That work stays in the script; a host function
for it would duplicate the language and broaden the lifetime contract.

When the two overlap, the host supplies the data and the identity, and the
script decides. `candidate.with()` is the model: rime keeps the candidate's
identity, while the script supplies the new text, comment or preedit.

Exposure is then decided in order; the first failing question decides the
answer.

| # | Question | If no |
| --- | --- | --- |
| 1 | Does one of the four entry points need it? | Not exposed |
| 2 | Is it a semantic or a representation? | Wrap it; do not expose the C++ type |
| 3 | Can a script hold it past its component's lifetime? | Copy the value, or hand out a lease |
| 4 | Would writing it bypass an invariant (notifications, segmentation, learning)? | Expose operations, not fields |
| 5 | Does it need an unexported symbol or internal header? | Do not do it; add an adapter |

Question 2 matters most. "This candidate came from the table dictionary, so
committing it can teach the user dictionary" is a semantic. `Phrase`,
`DictEntry`, `Spans` and `ShadowCandidate` are representations. The API exposes
the first and never the second.

Breadth is cheaper than ownership. Adding a name is not the cost; making its
shape and lifetime part of the contract is:

| Kind | Cost to add | Why |
| --- | --- | --- |
| Pass-through returning a scalar, string, copy or plain object | low | no new type, no lifetime |
| New object type a script may hold | high | its shape and lifetime become contract |
| Subscription (callback registration) | high | needs an unsubscribe story |
| Live reference into rime state | not at any price | no owner, no invalidation |

Four rules follow:

1. **Adding a name edits a surface test.** The surface tests enumerate what
   exists and what is absent. A new name is a reviewed change, not a side
   effect.
2. **Include a pass-through if it can be owned.** The bar is ownability, not
   necessity: an exported method that returns a value we can copy goes in
   without argument.
3. **A new shape needs a revision of this note.** The candidate protocol, the
   filter protocol, the per-entry fallback and handle lifetime are set once.
4. **A live reference or a subscription waits for an owner story.** Not because
   it is hard to bind, but because nothing can invalidate it yet.

Nothing is removed in a minor release. A name that has to go is deprecated for
one minor first.

Other plugins point the same way:

- librime's own gears are thin interfaces. The power comes from composing
  native `Memory`, `TranslatorOptions`, `Poet` and `UnityTableEncoder` per gear,
  so expose the semantics, not the composition graph.
- `librime-octagram` keeps its heavy work native and lets only config values
  cross.
- `librime-predict` shares one engine between a processor and a translator and
  uses context events; the gap it fills is shared state and events, not a bare
  `Engine`.
- `librime-lua` mirrors the object graph and is the counter-example: 40+ types,
  live references into containers, ownership transfer, file and dictionary
  writes, and C++ conventions in the API.

## Why the shapes are what they are

### Candidates are live views

Native learning decides whether a selected candidate is learnable with

```cpp
auto phrase = As<Phrase>(Candidate::GetGenuineCandidate(selected));
bool recognized = Language::intelligible(phrase, this);
```

A filter that rebuilds candidates from field values silently stops learning.
Version 1 did exactly that, because every value became a new `SimpleCandidate`.
Version 2 therefore hands back a **view**: a host object that points at rime's
candidate and exposes its fields as prototype getters.

This follows how JavaScript already treats host objects. `{ ...new Date() }`,
`{ ...new Map() }` and `{ ...document.body }` all produce a plain object that is
no longer the host object. The usual idiom for a modified copy is a method that
returns the same kind, such as `cloneNode()` or `clone()`. `candidate.with({...})`
is that method, and `{ ...candidate }` fails loudly with a message naming it.

`with()` can change `text`, `comment`, `type`, `preedit` and `quality`. `start`
and `end` say where the candidate was found and belong to the origin segment;
changing them is retranslation, not filtering, and learning keys off them. A
script that genuinely needs a different span yields a new candidate. `quality`
is a rank, not a location: a filter may raise or lower it while keeping the
same dictionary entry, which is why it is overridable.

`type` stays writable because the host itself relabels. Rime's `simplifier`
wraps a candidate in a `ShadowCandidate` of type `simplified`; sbsrf's `fix` and
`auto_length` do the same from Lua. Core then recovers the original label by
unwrapping, which is why the view reads `source`. Only the type is exposed that
way: core never asks a shadow for the genuine text or comment.

`type` is a kind, not an identity. Eight built-in components read it:

| Component | Reads `type` as |
| --- | --- |
| `speller` | auto-select only for `table` / `user_table` |
| `single_char_filter` | reorder only those two |
| `simplifier` | skip types in `excluded_types` |
| `table_translator` | build phrases from `table`, `user_table`, `sentence` |
| `punctuator` | punctuation iff `"punct"` |
| `contextual_translation` | group by consecutive `type` |
| `schema_list_translator` | `unfold`, `switch` |
| `commit_history` | merge adjacent same-`type` records |

It is not a class tag either: `Phrase` may be `"table"` or `"phrase"`, `Sentence`
is a `Phrase` fixed at `"sentence"`, and `ShadowCandidate` carries whatever its
creator chose. It is not unique in a round, and a script may legitimately change
it. Identity is the object, not the label.

A candidate a script creates is a plain string or object and is not learned.
`getSelectedCandidate()` returns plain data for the same reason: it cannot be
yielded back, so it does not need a live view.

### Config is values, not nodes

`get(path)` returns a JavaScript value; `set(path, value)` accepts the same
shapes. Lists become arrays and maps become objects, recursively. Typed getters
remain for compatibility. There are no `ConfigItem` handles, so a script cannot
hold a reference across a reload.

A map is walked through the C API's `config_begin_map`/`config_next`/
`config_end`, because `ConfigMap::begin`/`end` are not exported from a shared
rime. The C API walks the same tree inside `rime.dll`, so the result is the same
and links on Windows.

List entries are spelled `@0` in a path, as rime spells them. `get()` also
accepts a bare integer because that is what someone reading a JavaScript array
writes. The two spellings name the same node; having only one of them would
make a port read the list with one API and then fail with another.

Config writes change the loaded config in memory. Writing it back to disk is
absent because deployment, includes and reload have no defined order from a
component's point of view.

### Context: reads first, actions by effect

`Context` is fully exported, so binding it costs nothing on any platform.
Version 2 takes all of it except what cannot be owned: `setComposition`,
`menu` and the notifier accessors. The composition itself is exposed as a
read-only view, not as the C++ object.

Reads are plain values or copies. `commitHistory` is a copied array because the
accessor is inline and only reads `std::list` operations; `confirmPreviousSelection`
is deprecated in `context.h` and is not exposed.

Actions are grouped by what they make rime do, not by which C++ signal they
happen to use:

- **No recompose.** `select`, `deleteCandidate`, `confirmCurrentSelection`,
  `deleteCurrentSelection`, `beginEditing`, `clearTransientOptions`. These fire
  the select or delete signal, or no signal, and do not re-run segmentation or
  translation. `deleteCandidate` marks the segment and fires the delete signal;
  rime decides whether anything is removed.
- **Recompose.** `pushInput`, `popInput`, `deleteInput`, `clear`, `highlight`,
  `setOption`, `setProperty`. These fire the update signal and may start a new
  round. They are the ordinary editing surface and were kept from version 1.
- **Processor or option/property callback.** `refreshNonConfirmedComposition`
  and `clearNonConfirmedComposition` recompose synchronously, so they are
  refused while a translator, filter or segmentor is walking the current round.
  A processor is at a key boundary; an option/property callback is at rime's
  update boundary. An `update` callback is already inside `Compose` and is not
  allowed. Wanxiang's `charset_filter` refreshes from its option callback, not
  from its filter body. Call it once, at the end of the callback.
- **Processor only.** The remaining update actions: `setCaretPos`, `setInput`,
  `clearPreviousSegment`, `reopenPreviousSegment`, `reopenPreviousSelection`,
  `abortComposition`. No ported component has needed them elsewhere. The checks
  are runtime checks on the entry kind, not a second class.

The whole composition is a read-only view at `context.composition`. It exposes
`segments`, `back`, `empty`, the current range and `syllables`, because sbsrf
and Wanxiang scripts walk more than the last segment. It deliberately has no
`setComposition` or `menu`, which would hand a script rime's internals.
`syllables` is a plain array of half-open ranges, the union of the selected
candidates' boundaries and the segment bounds; the `Spans` and `Phrase` objects
stay on the host side.

The current segment is `context.segment`, a writable view, rather than an
argument to every handler: a filter's `Apply` has no segment parameter. It is a
view rather than `Composition::back()` because that returns a pointer into a
vector rime may reallocate. A view is valid for its call; a later use throws.

### Events are named subscriptions

Rime's notifiers are `boost::signals2` signals. Version 2 exposes them as named
subscriptions: `on(name, callback)` returns an object with `off()`. A
subscription is dropped when the component is destroyed, so forgetting `off()`
is not a leak. A callback that throws is logged and swallowed, because rime
emits the signal from its own C++ stack and a script must not unwind through it.
The `update` callback runs during `Compose`, so it is re-entrant.

There is no `Connection` object and no way to subscribe outside a component:
the subscription's lifetime is the component's.

### Handles are leases

Version 1's `WrapBorrowed` never checked whether the C++ object was still alive
and relied on a documentation promise not to store it. That is a
use-after-free waiting to happen. Version 2 hands out a lease: a validity flag
that the owning gear clears on destruction, so a later call throws a defined
error instead of reading freed memory.

The runtime is per process, and calls into JavaScript are serialised. A nested
call is safe because the runtime uses a recursive mutex and sets the deadline
only at the outermost entry.

### Keys are parsed by rime

A schema writes keys in rime's own names (`space`, `Control+j`, `` ` ``), and
`accept` strings are compared against incoming keys. Writing that table in
JavaScript would be a copy of rime's data, and comparing `repr` text fails
whenever the schema spelling is not canonical: the backtick is written `` ` ``
and comes back as `grave`. `parseKey` uses the exported key-name table and
returns numbers.

`send_sequence` has its own syntax — bare characters, braced names, modifiers —
and the first port got multi-character names wrong by sending their letters.
`parseSequence` uses rime's exported `KeySequence` parser, so the rules are
exactly those of a schema.

## Rejected requests

| Request | Asked by | Why not |
| --- | --- | --- |
| A write-through `candidate.genuine` | Wanxiang `super_filter`, `super_comment_preedit`, `auto_phrase`, `custom_phrase`; sbsrf `hint`; rime-ice `corrector` | The view already exposes a read-only `genuine` and `source` for the two facts a filter may use. Writing back into the earlier candidate would alias another filter's output; a filter returns `candidate.with(...)` instead. |
| `Memory`, `UserDb`, `LevelDb` | sbsrf `auto_length`, `hint`; Wanxiang `auto_phrase`, `super_lookup`, `charset_filter`, `context_reorder`, `super_replacer`, `super_sequence`, `super_tips` | Dictionary-layer implementation. `Memory` also has no `RIME_DLL` upstream and would not link on Windows. `LevelDb` is `UserDb`'s backend, has no `RIME_DLL` and no stable ABI, so the public path stops at `userDictionary()`. `dictionary` and `userDictionary` cover explicit names and the schema's namespace, and `reverse`/`reverseFile` cover reverse lookup; a candidate that must participate in native learning still needs a plugin-side adapter. |
| A generic component factory: `Component.Translator`, `rime.Processor(...)`, `component(kind, name)` | sbsrf `ascii_composer`, `selector`, `popping`; Wanxiang `custom_phrase` | The script would be assembling the engine. Composing a named gear is supported only through the typed `engine.processor(name, { namespace })` and `engine.translator(name, { namespace })` proxies. |
| `Spans` or `Phrase` objects, and a `composition:spans()` that returns them | Wanxiang `partial_commit`, `force_upper_aux`, `super_processor`, `super_lookup` | The data is now `candidate.syllables` and `composition.syllables`, plain arrays of half-open ranges. Exposing the objects would put rime's private containers in the contract. |
| `eval` / `load` | rime-ice `calc_translator`, `super_calculator` | Input as code. `sample/js/calculator_translator.js` parses instead. |
| `collectgarbage` | rime-ice `force_gc`, Wanxiang `random_tools` | The script does not own the heap; collection is automatic. |
| Rewriting what the user already committed, or a confirm-history API | sbsrf `editor`, `sp_editor` | Would let a component rewrite committed text. `setStatus("selected")` and `reopenPreviousSegment()` cover the supported cases. |
| A built-in "move candidate to index n" | four ordering filters | Each has a different rule. A helper belongs in a JavaScript library, because it shuffles data, not host state. |
| A candidate deletion API | `cold_word_drop`, `is_in_user_dict` | Suppression is a filter that yields nothing; `test/spec_test.cc` shows the whole component works. Real deletion is a dictionary operation. |
| Per-candidate cancellation of learning | `cold_word_drop` | Needs the dictionary layer. Hiding a candidate from the menu is the supported answer. |

Requests that no corpus script could express are judged in
[`doc/porting.md`](porting.md#needs-the-corpus-cannot-show); they are not
evidence of a gap.

The syllable row is now shipped: `candidate.syllables` and
`composition.syllables` carry the same ranges as librime-lua's `spans()`, built
from `Spans::vertices()` and the inline `Phrase::spans()`. The upstream change
is one accessor; the plugin keeps the byte-to-character conversion and the
segment union.

The `Memory` row is qualified too: the name forms cover an explicit dictionary
name, and `dictionary(engine, { namespace })` / `userDictionary(engine,
{ namespace })` read the namespace's `prism`, `packs`, `user_dict`, `db_class`
and `enable_user_dict`. `Memory` itself stays out; the namespace form is
documented in [`js-api.md`](js-api.md).

## Accepted limitations

Each has a way to live with it.

**A candidate's spelling.** Only `preedit` and `comment` are readable. A
component that needs the pinyin scrapes the comment (`［gei yu］`), as
`corrector` does, with `translator/spelling_hints` providing it. This is
fragile if the mode changes; the alternative is exposing dictionary entries.

**Undoing a confirmation.** There is no "unconfirm" call.
`reopenPreviousSegment()` is not one: it reopens the trailing zero-length
segment rime keeps for pending input. A processor writes
`segment.setStatus("selected")` instead, and rime's own editor then treats the
segment as re-editable.

**Partial commit inside a segment.** Cut with `composition.syllables` and
`input.slice`: the spans are the alignment rime itself uses for caret movement.
A segment boundary alone is not enough when the cut falls inside a segment.

**Learning.** `userDictionary(name)` and `userDictionary(engine, { namespace })`
can query and update the user dictionary explicitly, but they do not pretend to
be the composition's native learning transaction. A component that should learn
from the current selection still needs a plugin-side native memory adapter;
`dictionary` and `reverse` only read, and `store` keeps a component's own small
map.

**Two components on one candidate.** A filter sees the previous filter's output,
not the dictionary's. Order the filters in the schema with that in mind.

## Changes from version 1

- A filter that yields upstream candidates back now keeps their identity, so
  native learning resumes. Its input can be read ahead and replayed; an error
  returns what was consumed plus the unread upstream.
- `{ ...candidate, comment }` becomes `candidate.with({ comment })`. The old
  form fails loudly and names the fix.
- `type` keeps its meaning; `source` is added beside it.
- `store` holds JSON values instead of strings and gains `keys()`; `entries()`
  returns parsed values in an object with no prototype. `set(key, undefined)`
  no longer deletes; `delete(key)` is the only removal.
- `engine.shared` lives as long as any component of its engine, is dropped with
  the last component, and has no prototype.
- `processKey` injects a synthetic key, so it is not recorded in commit
  history. No shipped sample uses this entry point.
- New reads and actions on `Context`, `pageDownCycle`, nested config reads,
  events, `userDictionary`, `projection`, `reverseFile`, and
  `apiVersion`/`version`/data directories on `rime`: additions only.
- `apiVersion` is the contract revision (`2`); it is independent of the package
  version and only changes with an incompatible contract change.
- `create({ name })` receives the identity, not the raw specifier. A bare name
  in a schema directory gains the schema prefix; a flat name is unchanged.
- `create({ name, namespace })` adds the alias after a second `@` and makes it
  the config section, as rime does for native gears. Without an alias the
  namespace is the schema-scoped identity, so config is isolated by default.
- A malformed `RIME_JS_*` value is ignored with a warning.

## Out of scope

Sandboxing, async handlers, `js_formatter`, `js_grammar`, raw `Memory`,
`UserDb`, `LevelDb`, cross-component event buses, and any API that needs an
unexported librime symbol. `dictionary`, `reverse`, `userDictionary`,
`projection` and `store` are in scope; a translator that
should learn from the current selection still needs a plugin-side native memory
adapter configured per component, not a raw `UserDictionary` handle.

## Evidence

Of 57 registered components in rime-ice, sbsrf and Wanxiang, 47 are product
components, 7 work around a host gap, and 3 are packaging or logging. 39 of the
57 can be expressed with this API. The classification, the component
specifications and the five pilots are in [`doc/porting.md`](porting.md).
