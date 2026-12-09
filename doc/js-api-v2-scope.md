# JavaScript API v2: what to expose, and in what form

Status: implemented. `doc/js-api.md` is the reference for what a script sees;
this note records why the surface looks the way it does — what each entry point
needed, what was considered and rejected, and what is deliberately left out.

The question is not which librime classes are useful, but which semantics a
component needs, and whether they can be expressed without handing over
librime's internal representation. The four entry points are the map:
everything a script can reach must be justified by one of them.

## Starting point

v1 already has the right shape and v2 keeps it:

- scripts get plain data and iterables, never a librime object;
- config is read through string paths, not `ConfigItem` handles;
- `Menu`, `Translation`, `Candidate` subclasses, `Memory`, dictionaries and the
  `Service`/`Session`/`Deployer` group are absent;
- candidate output is a spec, so no script constructs a `Candidate`.

`type` already means "what kind of candidate", and nothing was built on it that
v2 has to unpick.

## Naming and lookup

A schema names a component with `<class>@<specifier>`. Rime splits on `@`
(`ticket.cc`), so the specifier becomes `name_space` verbatim, and v1 uses that
one string for four unrelated jobs:

| Job | Wants |
| --- | --- |
| find the module | a path or a search name |
| read `<name>/enabled` from the schema | a config path |
| default the candidate `type` | a short label |
| label log lines, and reach `create({ name })` | a short label |

Those jobs disagree as soon as the specifier carries syntax for the first one.
librime-lua shows the damage: `*name` means "load this file through `require`"
in 419 of the 429 references in rime-ice, Wanxiang and sbsrf, and because the
`*` stays in `name_space`, nine places in those scripts strip it by hand before
building a config path:

```lua
env.name_space = env.name_space:gsub('^*', '')
config:get_string(env.name_space:gsub("^*", "") .. "/week")
```

So v2 keeps the two notions apart:

- **specifier**: what the schema writes; may be a path or a name.
- **identity**: a short clean name derived from it, used for the config key,
  the default `type`, log labels and `create({ name })`.

### The specifier grammar

No sigil is needed, because the resolver has one defined order:

| Specifier | Resolves to |
| --- | --- |
| `./x.js`, `../x.js`, `/abs/x.js` | exactly that file |
| `name` | `js/name.js`, then `js/name/index.js`, then export `name` of `rime.js` |
| `sub/name` | `js/sub/name.js`, then `js/sub/name/index.js`; no `rime.js` fallback |

librime-lua needed `*` because `require`'s namespace and the globals `rime.lua`
defines are disjoint, so a name alone cannot say which is meant. Here both
live on one search path and the file is tried first, which is already a
documented rule, so a prefix would only add a second spelling of the same
thing.

`*` is still accepted, because a user porting a component copies the specifier
from a Lua config. It is stripped, it changes nothing, and the first one seen
per component is logged once at WARNING so the user learns it is not needed:

```
js: ignoring the '*' in '*date_translator'; it is a Lua convention and has no effect here
```

### Identity

Computed from the specifier, in this order:

1. drop a leading `*`;
2. drop a leading `./`;
3. drop a trailing `.js`;
4. drop a trailing `/index`;
5. for `../…` or an absolute path, keep only the file name, because a path that
   escapes the search root must not become a config key.

| Specifier | Identity | Config key | Default `type` |
| --- | --- | --- | --- |
| `date_translator` | `date_translator` | `date_translator/enabled` | `date_translator` |
| `*date_translator` | `date_translator` | same | same |
| `sub/date` | `sub/date` | `sub/date/enabled` | `sub/date` |
| `./date.js` | `date` | `date/enabled` | `date` |
| `./sub/date.js` | `sub/date` | `sub/date/enabled` | `sub/date` |
| `./sub/index.js` | `sub` | `sub/enabled` | `sub` |
| `../shared/date.js` | `date` | `date/enabled` | `date` |

Keeping `sub/` in the identity is deliberate: two files called `date` in
different directories must not read each other's config. The one exception is
step 5, where the original path cannot be spelled as a config key.

The module cache is keyed by the resolved canonical path, not by the identity,
so two specifiers that reach one file still share one instance (v0.2.0 fixed
that; the identity change does not touch it).

## Two boundaries

**Script to plugin** is the contract below. **Plugin to librime** is which
symbols the plugin itself may link.

The Windows work priced the second one: `TagMatching`, `Config`'s setters,
`Menu`, `Composition::GetPrompt` and `ModuleManager` are not exported from
`rime.dll` (see `doc/windows-abi.md`). Hence:

> An API that needs an unexported symbol or a built-in gear's internal header is
> not a v2 API. Add an adapter on public headers, or export it upstream first.

librime-lua breaks that rule in `LuaFilter : Filter, TagMatching`,
`LTableTranslator : TableTranslator` (which also reaches `protected` members)
and `LuaMemory : public Memory`.

## Threat model: trusted extension

v1 registers quickjs-ng's `std` and `os`, so a script can call `std.writeFile`,
`std.popen`, `os.remove` and, on Unix, `os.exec`. `doc/js-api.md` therefore
cannot say config writing is withheld because a script must not touch user
files. The real reason is that writing config back has no defined
deploy/reload semantics.

Selection criteria are stability, correctness, lifetime and ABI, not
sandboxing. A sandbox would first have to replace `std`/`os` and constrain
module resolution; permission checks on an open runtime buy nothing.

## Selection criteria

Apply in order; the first failure decides.

| # | Question | If no |
| --- | --- | --- |
| 1 | Does one of the four entry points need it? | Not exposed |
| 2 | Is it a semantic or a representation? | Wrap it; do not expose the C++ type |
| 3 | Can a script hold it past its component's lifetime? | Copy the value, or hand out a lease |
| 4 | Would writing it bypass an invariant (notifications, segmentation, learning)? | Expose operations, not fields |
| 5 | Does it need an unexported symbol or internal header? | Do not do it; add an adapter |

Criterion 2 matters most. "This candidate came from the table dictionary, so
committing it can teach the user dictionary" is a semantic. `Phrase`,
`DictEntry`, `Spans` and `ShadowCandidate` are representations.

## Growing the surface

The first batch is deliberately narrow. Breadth grows; shape does not.

Breadth is cheap, so the default leans towards including. What is expensive is
not binding a method but owning it, and the cost differs by kind:

| Kind | To add | Why |
| --- | --- | --- |
| Pass-through returning a scalar, string, copy or plain object | cheap | no new type, no lifetime |
| New object type the script may hold | expensive | its shape and lifetime become contract |
| Subscription (callback registration) | expensive | needs an unsubscribe story |
| Live reference into rime state | not at any price | no owner, no invalidation |

Four rules:

1. **Adding a name edits a surface test.** SL-01..SL-06 and CT-14 enumerate
   what exists and what is absent. A new name is a reviewed change, not a side
   effect.
2. **Take it if a plugin plausibly needs it and it can be owned.** The bar is
   ownability, not necessity: a pass-through to an exported method that returns
   a value we can copy goes in without arguing.
3. **A new shape needs a revision of this note**, not a patch: the candidate
   protocol, the filter protocol, the per-entry fallback and handle lifetime
   are set once.
4. **A live reference or a subscription waits for an owner story.** Not because
   it is hard to bind, but because nothing can invalidate it yet.

Nothing is removed in a minor release; a name that has to go is deprecated for
one minor first.

## References

| Reference | Surface | Lesson |
| --- | --- | --- |
| `src/rime/gear` | Four thin interfaces; power comes from `Memory`, `TranslatorOptions`, `Poet`, `UnityTableEncoder` composed per gear | Expose semantics, not the composition graph |
| `librime-octagram` | Registers a `Grammar`; reads its binary DB through `Config`, `MappedFile`, `ResourceType` | Heavy work stays native; only config values cross |
| `librime-predict` | Processor and translator share one `PredictEngine`, subscribe to context signals, edit the composition | The gap is shared state and events, not a bare `Engine` |
| `librime-lua` | Mirrors most of the object graph | The counter-example |

What librime-lua carries, and v2 must not: 40+ types including `Memory`,
`Dictionary`, `UserDictionary`, `DbAccessor`, `Notifier`, `Connection`; live
references into containers (`Context.composition` returns `Composition&`,
`Composition.back()` returns a `Segment*` into the vector); ownership transfer
(`apply_schema` calls `release()`); file and dictionary writes; inheriting
built-in gears; type-hierarchy leakage (`to_phrase`, `to_sentence`, a `set_text`
that silently ignores non-`SimpleCandidate`s); and C++ conventions in the API
(`snake_case`, `_end`, `kVoid`, `nil` for optional).

## Per-entry contract

| Entry | Receives | Returns | Side effects |
| --- | --- | --- | --- |
| translator | `input`, `SegmentInfo` (the writable view below) | iterable of specs, views or strings | edits its segment |
| filter | re-playable upstream of views, `tagsMatch(segment)` | same | edits its segment |
| segmentor | `SegmentationInfo` | `{ segments?, stop? }`, `false`, or undefined | adds segments via the return value; edits the current one |
| processor | `KeyInfo` | `"accepted" \| "rejected" \| "noop"` | context operations, key injection, commit |

- Return values are interpreted, never cast. A translator returning `undefined`
  means "no candidates"; a processor returning an unknown string is an error,
  because a typo must be loud.
- Every handler error is contained: log once, fall back to the neutral
  behaviour. The fallback per entry point is part of the contract.
- Iterables are consumed lazily and closed early, so `finally` and `using` run
  promptly.

## `type` is a kind, not an identity

`type` stays rime's semantic field. Eight built-in components read it:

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

It is not a class tag either: `Phrase` may be `"table"` or `"phrase"`,
`Sentence` is a `Phrase` fixed at `"sentence"`, and `ShadowCandidate` carries
whatever its creator chose. It is not unique in a round, and a script may
legitimately change it, which is how shadowing works.

So `type` answers "what kind of candidate", never "is this the candidate you
gave me". Identity is the object.

## Candidates handed back are live views

`ProcessSegmentOnCommit` requires the selected candidate to satisfy
`As<Phrase>(Candidate::GetGenuineCandidate(...))`, or `Language::intelligible`
refuses it. A filter that rebuilds candidates from field values therefore stops
native learning silently; v1 does exactly that, because `CandidateFromValue`
always builds a `SimpleCandidate`.

JavaScript treats this as normal: live host objects do not survive a spread.

| Expression | Result |
| --- | --- |
| `{ ...new Date() }` | `{}`; not a `Date` |
| `{ ...new Map([[1, 2]]) }` | `{}`; not a `Map` |
| `{ ...document.body }` | some properties; not a DOM node |
| `{ ...postcssNode }` | some properties; no methods |

The idiom for a modified copy is a derivation method returning the same kind:
`cloneNode()`, `clone({ ... })`, `.set({ ... })`, `cloneElement(el, props)`.

v2 follows it:

- A candidate a script may hand back is a **view**: a host class whose fields
  are prototype getters. Reading, destructuring and `JSON.stringify` (via
  `toJSON`) give the seven data fields; `source` is a further view-only read
  that is deliberately not serialised, because a copy has no provenance.
- `Object.keys(view)` is empty, so `{ ...view }` is `{}`. Yielding that is a
  candidate without `text`, which already ends the round; the message names the
  fix: `use candidate.with({ ... })`.
- `view.with({ comment })` returns a new view: same identity, overrides
  applied. This is the documented way to modify a candidate.
- Overridable: `text`, `comment`, `type`, `preedit`. `start`, `end` and
  `quality` belong to the origin segment; passing one to `with()` is an error
  rather than a silent detach from what the candidate learns into.
- `type` is overridable because the host itself relabels: `simplifier` turns a
  candidate into a `ShadowCandidate` of type `simplified`, and sbsrf's `fix` and
  `auto_length` do the same from a script. What core then needs is the label it
  came from — `speller` and `single_char_filter` both call
  `GetGenuineCandidate(...)->type()` — so a view carries `source` for it, equal
  to `type` until something relabels. Only the type is readable that way: core
  never asks for the genuine text or comment, and the components that do
  (`super_filter`, `auto_phrase`) are negotiating filter order, which the schema
  settles.
- Yielding the view unchanged keeps the original candidate; that is the common
  case.
- A view lives only as long as its translation. Yielding an old one ends the
  round with a logged error, like a candidate without `text`.
- Anything that crossed a serialisation boundary is data, not a view: a JSON
  round trip, `structuredClone`, or a hand-built object. It becomes a new
  candidate and is not learned. One rule: **identity lives in the object, a
  copy is data.**
- Views are frozen, so `candidate.comment = "x"` throws.

The seven data fields, on a view or a plain spec, plus `source` on a view:

```js
{
  text, comment, preedit,   // strings
  quality,                  // number, higher wins
  type,                     // string; the kind, overridable
  start, end,               // numbers; range in the input
  source,                   // view only; the kind it was produced with
}
```

Shape follows what a script may do with it: `filter`'s upstream is a view,
because it may be yielded back. `context.getSelectedCandidate()` is plain
`CandidateSpec`, because it cannot.

New candidates stay as today: a string or a plain object with `text` becomes a
`SimpleCandidate` with the segment's defaults, and is not learned.

Two places change with the implementation:
`sample/js/drop_short_filter.js` and
`FilterConsumesTranslationAndAddsComment` in `test/gear_test.cc`.

## Config is values, not nodes

- `get(path)` returns a JS value, `undefined` when absent, `null` when present
  and empty; `set(path, value)` writes the same shapes.
- A list reads as an array and a map as an object, recursively. A map is walked
  through the C API's `config_begin_map`, because `ConfigMap::begin/end` are not
  exported from a shared build.
- Typed getters stay for compatibility.
- No `getItem`/`setItem`/`getList`/`getMap`/`ConfigValue` handles: the tree is
  copied in and out, so a script cannot hold a reference across a reload.
- No file I/O; writing back interacts with deployment, includes and reload, and
  no such path is defined.

## Context and Engine

`class RIME_DLL Context` exports every member, so binding the rest of it costs
nothing on any platform. v2 therefore takes all of it except what cannot be
owned: `composition`, `setComposition`, `menu` and the notifier accessors.

Reads, all plain values or copies:

| Member | Result |
| --- | --- |
| `input`, `caretPos`, `confirmedPos` | string, number, number |
| `segments` | `SegmentInfo[]`, with `hasMenu` rather than a `Menu` |
| `commitHistory` | `{ type, text }[]`, oldest first, at most 20 |
| `options`, `properties` | read-only string-keyed objects |
| `isComposing`, `hasMenu`, `hasFinishedComposition` | boolean |
| `getCommitText`, `getScriptText` | string |
| `getPreedit` | `{ text, caretPos, selStart, selEnd }` |
| `getCandidatePreview` | `{ textBeforeSelection, selectedText, textAfterSelection }` |

Actions, grouped by which entry may call them. The grouping follows
measured use, not mechanism: each group says which signal it fires.

**Any entry, no recompose.** These fire `select_notifier_` or
`delete_notifier_`, or no notifier at all, so segmentation and translation do
not run again:

| Member |
| --- |
| `select`, `deleteCandidate`, `confirmCurrentSelection`, `deleteCurrentSelection` |
| `beginEditing`, `clearTransientOptions` |

`deleteCandidate` marks the segment and fires the delete signal; rime decides
whether anything is removed.

**Any entry, kept from v1.** These fire `update_notifier_`, so they do re-run
segmentation and translation. v1 ships them to every entry and they are the
ordinary editing surface, so removing them would break working scripts:

| Member |
| --- |
| `pushInput`, `popInput`, `deleteInput`, `clear`, `highlight` |

**Any entry, one exception.** `refreshNonConfirmedComposition` and the
`clearNonConfirmedComposition` before it fire `update_notifier_`, which reaches
`ConcreteEngine::Compose` and re-runs segmentation and translation. That is
what they are for: a filter that changes which candidates should exist needs
the menu rebuilt. Wanxiang's `charset_filter` calls it from a filter, and
rime-ice's `cold_word_drop` from a processor.

| Member | Note |
| --- | --- |
| `refreshNonConfirmedComposition` | re-enters `Compose` synchronously |
| `clearNonConfirmedComposition` | pops unconfirmed segments; only useful before a refresh |

The call is supported, and it is the one place a handler can end up inside
itself. A guard against re-entering the same component would be the next step;
until then the documented advice is: call it once, at the end of the handler,
and do not call it from a translator that the refresh will run again.

**Processor only.** The rest of the `update_notifier_` actions, where no ported
script has been seen to need them from another entry:

| Member |
| --- |
| `setCaretPos`, `setInput`, `clearPreviousSegment` |
| `reopenPreviousSegment`, `reopenPreviousSelection` |
| `abortComposition` |

Per-entry gating needs the handle to know which component owns it: the context
wrapper carries the entry kind, and a processor-only method called from another
kind throws. It is a runtime check, not a second class.

### Subscribing to events

Rime's notifiers are `boost::signals2` signals (`signal` and `connection` are
aliased in `common.h`), and v2 exposes them as named subscriptions rather than
as `Connection` objects. A factory is the place to register, because it runs
once when the component is created:

```js
export function create({ engine }) {
  const { context } = engine;
  context.on("commit", () => { /* ... */ });
  return { process(key) { return "noop"; } };
}
```

| Event | Fires on | Argument |
| --- | --- | --- |
| `commit` | a commit | none |
| `update` | composition changed | none |
| `select` | a candidate selected | none |
| `delete` | a candidate deleted | none |
| `abort` | composition aborted | none |
| `optionUpdate` | an option changed | option name |
| `propertyUpdate` | a property changed | property name |
| `unhandledKey` | a key reached no processor | `KeyInfo` |

- `on` returns a subscription with `off()`. Every subscription a component
  creates is dropped when the component is destroyed, so forgetting `off()` is
  not a leak.
- A callback that throws is logged and swallowed. Rime emits these signals from
  its own C++ stack; an exception escaping a script callback would unwind
  through rime, which is worse than losing one handler invocation.
- A callback runs synchronously inside the engine, so a context action taken
  there re-enters the engine exactly as it would from a handler. The `update`
  callback in particular runs during `Compose`.
- No `Connection`, no signal object, and no way to subscribe outside a
  component: the subscription's lifetime is the component's.

### The current segment

A translator, filter and segmentor all need to say something about the segment
they are working on: add a tag so a later translator or filter applies, set a
prompt, or mark it selected. Wanxiang does this through
`context.composition:back()` and then writes `segment.tags` or `segment.prompt`.

`context.segment` is the segment of the current call, as a **writable view**:

| Member | Kind |
| --- | --- |
| `start`, `end`, `length`, `status`, `selectedIndex`, `prompt` | readable |
| `tags` | read-only array |
| `hasTag(tag)`, `addTag(tag)`, `removeTag(tag)` | reads and edits the live tag set |
| `setPrompt(text)` | writes the segment's prompt |
| `setStatus(name)` | `"void"`, `"guess"`, `"selected"`, `"confirmed"` |

The `SegmentInfo` a translator or segmentor receives is this same view, so
either handle writes to the same segment. Writes go to what rime is holding, so
they take effect for the rest of the round. The view is a lease: valid during
the call, and a later use throws.

It is `context.segment` rather than an argument because a filter's `Apply` has
no segment parameter, and it is a view rather than `composition` because
`Composition::back()` hands out a pointer into a `vector` that rime may reallocate.

`commitHistory` is a copy: `Context::commit_history()` is inline and only
`std::list` operations are read, so it needs no unexported symbol.

`confirmPreviousSelection` is marked deprecated in `context.h` and is not
exposed.

Nesting itself is safe: `Runtime::Access` uses a recursive mutex and sets the
deadline only at the outermost entry. The problem is what the recursion does,
not the runtime.

`Engine`: `commitText` and `processKey` (synthetic, decision 6). Not
`activeEngine`, `applySchema` or `compose`.

`Schema`: add `pageDownCycle` beside the existing fields.

## The `rime` module

| Export | Meaning |
| --- | --- |
| `Context`, `Config`, `Schema`, `Engine` | constructors that reject construction, for `instanceof` |
| `apiVersion` | the plugin's own contract version; lets a test skip instead of fail |
| `version` | librime's version string |
| `userDataDir`, `sharedDataDir` | from the deployer |
| `parseKey`, `parseSequence` | the key-name and key-sequence parsers rime already has |

Nothing else. No factory functions that build a component by name, and no
`Service`, `Session` or `Switcher`.

## Lifetime: leases

`WrapBorrowed` never checks whether the C++ object is alive;
`doc/js-api.md` compensates with "do not store it at module level". That is a
use-after-free behind a documentation promise. v2 hands out a lease: a validity
flag that the owning gear clears on destruction, so a later call throws a
defined error instead of reading freed memory.

## Deliberately not exposed

| Group | Items | Reason |
| --- | --- | --- |
| Object graph | `Composition`, `Segmentation`, `Menu`, `Translation` methods, `Candidate` subclasses, `Phrase`, `Spans`, `Poet`, `Memory` | Representation changes; writes bypass invariants; mostly unexported |
| Ownership and globals | `Service`, `Session`, `Deployer`, `Registry`, `ModuleManager`, `Switcher`, `Engine::Create`, `ApplySchema`, `activeEngine` | Process-wide lifetime and authority |
| Storage | config file I/O, `Dictionary`, `UserDictionary`, `Memory`, `Code`, `DbAccessor` | Transactions, threading, learning invariants |
| Mechanism | `Notifier`/`Connection` objects (named subscriptions replace them), raw enums, out-parameter optionals, building components by name | Re-entrancy, lifetime, namespace pollution |
| Entry points | `js_formatter`, `js_grammar` | Neither is injected through a schema `Ticket`: the formatter is hard-coded in the engine, grammar is a `Poet` service |

## v1 defects v2 fixes

1. **Filter fallback is not a fallback.** `Apply` returns the original
   translation after a synchronous throw, but the script may have consumed part
   of it; a throw during iteration is caught in `JsTranslation::Next`, sets
   exhausted, and drops every remaining candidate. Fix: the filter input is a
   tee, so an error replays what was consumed plus the unconsumed upstream.
2. **Candidate identity is lost at the filter boundary.** Fixed by the view
   shape above, not by a field.
3. **A handler returning `undefined` logs an error.** `Value::empty()` only
   means "no value object", so `return;` reaches `JsTranslation` as an
   iterable, throws "value is not iterable" and is logged. The result is right,
   the log is wrong.
4. **Read gaps**: no way to read a config list; no `input`, `caretPos`,
   segment list or commit history.
5. **Borrowed handles**, as above.

Each has a matching test in `doc/contract-tests.md`.

## Decisions

| # | Question | Chosen |
| --- | --- | --- |
| 1 | Threat model | Trusted; fix the config rationale |
| 2 | Filter candidate and fallback | Live view plus a tee |
| 3 | Learning and dictionaries | None; a JS translator's candidates are not learned |
| 4 | Events and shared state | None in v2; named events and a per-engine store are v3 shapes |
| 5 | Handle lifetime | Lease |
| 6 | `processKey` | Synthetic, under the current name |
| 7 | Candidate identity | Live view: getters, `with()`, spread is an error, `type` stays a kind |
| 8 | Config read | Nested `get` |
| 9 | Data directories | Expose `userDataDir` and `sharedDataDir` |
| 10 | `commitHistory` | In v2: a copied array of `{ type, text }` |
| 11 | How the surface grows | Include pass-throughs that can be owned; a new shape needs a note revision; live references wait for an owner story |
| 12 | Context breadth | All of `Context` except `composition`, `setComposition`, `menu` and the notifier accessors |
| 13 | Composition-rewriting actions | `refreshNonConfirmedComposition` from any entry, because a real filter needs it; the rest processor-only until a need appears |
| 14 | Naming | One specifier grammar with no sigil; identity derived from it and used for config, `type` and logs; `*` accepted, stripped, warned once |
| 15 | Events | Named subscriptions in v2, dropped with the component; callbacks cannot throw into rime |

Decision 6 is a behaviour change: v1 calls `Engine::ProcessKey`, and
`ConcreteEngine::ProcessKey` pushes a non-synthetic key into the commit history,
where `encode_commit_history` and the predict plugin read it. The built-in
composers that inject keys use `ProcessSyntheticKey` for that reason. No shipped
sample uses this entry point.

## Effect on scripts

- No resource becomes unreachable; three behaviours change and one idiom does.
- A filter yielding upstream candidates back now preserves identity, so native
  learning resumes. Yielding a candidate unchanged still works.
- `{ ...candidate, comment }` becomes `candidate.with({ comment })`; the old
  form fails loudly and names the fix.
- `type` keeps its meaning and its eight consumers.
- `processKey` no longer records injected keys.
- New reads and actions on `Context`, `pageDownCycle`, nested config reads,
  events, and `apiVersion`/`version`/data directories on `rime`: additions only,
  nothing existing changes.
- `create({ name })` now receives the identity, not the raw specifier. For a
  plain name the two are the same string, so only `*name` and path specifiers
  change, and only for the better: `<name>/enabled` now points at the schema
  section the user actually wrote.
- A malformed `RIME_JS_*` value is refused (already true since 0.2.0).

## Out of scope for v2

Sandboxing, async handlers, `js_formatter`/`js_grammar`, dictionary or user-dict
access, cross-component event buses, and any API needing an unexported librime
symbol. If a JS translator should learn, that goes through a plugin-side native
memory adapter configured per component, not an exposed `UserDictionary`.

## How far the three corpora get

Measured per registered component: 39 of 57 are expressible in v2, 18 are not.
`doc/component-specs.md` has the classification and the specifications the
counts rest on; `doc/api-decisions.md` records what each missing piece would
cost and why it was turned down.

| Corpus | Expressible | Not expressible | Why |
| --- | --- | --- | --- |
| rime-ice | 21 / 23 | `lunar`, `search` | a reverse-lookup database file; dictionary learning |
| sbsrf | 11 / 15 | `ascii_composer`, `selector`, `popping`, `auto_length` | constructing a built-in processor; `Memory` |
| Wanxiang | 7 / 19 | `auto_phrase`, `charset_filter`, `context_reorder`, `custom_phrase`, `force_upper_aux`, `partial_commit`, `super_english`, `super_lookup`, `super_processor`, `super_replacer`, `super_sequence`, `super_tips` | `Memory`, `LevelDb`, a reverse database, component construction, `composition:spans()` |

The counts are lower than an earlier pass that counted grep hits per file: nine
of the 57 components exist only to compensate for a host limitation, and the
sharpened classification (per component, from a specification) is what makes
that visible.

What the corpora settled, as additions rather than shapes:

- `preedit` became overridable through `with()` when the stroke filter asked to
  change what is shown without changing what the candidate is.
- `source` was added beside `type`, because the host relabels (its own
  `simplifier`) and its gears recover the original type by unwrapping a shadow.
  The view exposes that one fact, not the shadowed candidate.
