# JavaScript component API

A component is an ES module that rime loads when a schema names it. This
document is its contract: what the host passes in, what it expects back, and
what a script can rely on. It describes API version 2, the value of
`rime.apiVersion`. [`contrib/rime.d.ts`](../contrib/rime.d.ts) declares the same
surface for editors, and [`doc/naming.md`](naming.md) records why each name is
spelled as it is.

## Runtime

The plugin embeds quickjs-ng with its standard library modules. `std` and `os`
are registered and must be imported rather than used as globals:

```js
import * as std from "std";
```

`console` is always available; see "Logging".

The engine is small on purpose. The baseline is ECMAScript 2026, but the
bundled quickjs-ng build does not yet provide every ES2026 API. These are
absent:

| Feature | What to do instead |
| --- | --- |
| `Intl` | No locale-aware formatting. Use `Date` and your own helpers. |
| `Temporal` | Not available in this build; `Date` is the only date type. |
| `structuredClone` | Deep-copy with `JSON.parse(JSON.stringify(value))`. |
| `AbortController` | Cancellation is not observable from a script. |

`Intl` is ECMA-402 and `Temporal` is part of ECMAScript 2026; both are in the
target runtime, but this quickjs-ng build does not yet implement them, so a
component that uses them must feature-detect and fall back to `Date`.
`structuredClone` and `AbortController` are host APIs, not ECMAScript. A date
string such as `2026年12月7日` comes from code like
[sample/js/utils/date.js](../sample/js/utils/date.js) until `Temporal` is
available.

The language baseline is ECMAScript 2026. Features standardized after it are
not part of the contract, even when the bundled engine has them. Within the
baseline the plugin uses modules, classes, generators, `Promise`, `WeakRef`,
`FinalizationRegistry`, and explicit resource management (`Symbol.dispose`,
`DisposableStack`, `using`). The host, however, never drains the engine's job
queue and never awaits a handler result, so write handlers as synchronous
functions or generators: a `Promise` returned from a handler is not resolved
and `async` handlers do not work.

## Loading a component

A schema names a component as `<class>@<specifier>`. The specifier is a bare
name, an explicit path, or `module@alias`.

A **bare name** is resolved in the current schema's scope first:

1. `<user data>/js/<schema id>/<specifier>`, then `.js`, then `/index.js`.
2. The same three forms under `<shared data>/js/`.
3. `<user data>/js/<specifier>`, then `.js`, then `/index.js`.
4. The same three forms under `<shared data>/js/`.

An **explicit path** (contains `/`) is resolved from the js root and is never
schema-scoped: an absolute path as is, `./`/`../` against the process directory
then the roots, otherwise the roots. If a bare name matches no file, the export
called `<specifier>` in `rime.js` is used, user data first; an explicit path does
not fall back to exports.

Two values come out of the resolution:

- the **identity** is the resolved path relative to the js root: a schema file
  keeps the schema prefix, a flat file keeps its name, and an explicit path
  keeps its root-relative spelling without `./`, `.js` or `/index`. A path that
  escapes the root keeps only the file name. It is `name` in
  `create({ name })`, the default candidate `type`, and the log label;
- the **namespace** is the explicit alias, or the identity when there is none.
  It is `namespace` in `create({ namespace })` and the config prefix.

| Specifier in schema `luna_pinyin` | Resolved file | Identity (`name`) | Namespace |
| --- | --- | --- | --- |
| `date_translator` | `js/luna_pinyin/date_translator.js` | `luna_pinyin/date_translator` | same |
| `date_translator` (flat only) | `js/date_translator.js` | `date_translator` | same |
| `other/date_translator` | `js/other/date_translator.js` | `other/date_translator` | same |
| `date_translator@luna_date` | `js/luna_pinyin/date_translator.js` | `luna_pinyin/date_translator` | `luna_date` |
| `./date.js` | `js/date.js` | `date` | same |

A second `@` fills rime's alias slot, which the plugin reads as the instance
alias; a literal `@` in a module path is not supported. `/` separates path
segments and a dot is part of a file name. Lua's dotted `require` names,
`*foo*bar` tables, leading `*` and the `*T`/`*F`/`*P` role suffixes are not
carried over; remove them when porting a schema. `kind` already says whether a
component is a translator, filter, segmentor or processor.

A relative import inside a module, such as `./utils/date.js`, is resolved
against the file that imports it. Module names are canonical, so two spellings
of one file, `./helper.js` and `./sub/../helper.js`, are one module and share
its state.

The module provides its handlers in one of three shapes:

```js
// 1. Factory: the closure is the component's instance state.
export function create({ engine, name }) {
  const cache = new Map();
  return {
    translate(input, segment) { /* ... */ },
    dispose() { cache.clear(); },
  };
}

// 2. Bare exports, for stateless components.
export function translate(input, segment) { /* ... */ }

// 3. Single-file shape, in rime.js only: the export is either a factory or,
//    if it is an object, the handlers themselves.
export function date_translator({ engine }) {
  return { translate(input, segment) { /* ... */ } };
}
```

If the module exports `create`, it is called with `{ engine, name }` and its
return value is the handler object; otherwise the module namespace itself is
the handler object. An export taken from `rime.js` may also be a function, which
is called the same way.

A component that fails to load, or whose `create` throws, is disabled: every
call falls back to the neutral behaviour described below. The error, with its
script stack, is logged once at that point.

### `dispose()`

Called once when the component is destroyed (engine reload, schema change,
plugin shutdown). It must be idempotent and must not throw. A throw is logged
and swallowed so teardown always completes. Nothing in the host calls into the
component afterwards.

The handler object may name it either way:

```js
export function create() {
  return {
    translate() { /* ... */ },
    dispose() { /* ... */ },              // or
    [Symbol.dispose]() { /* ... */ },
  };
}
```

Both are accepted. If a component defines both, `dispose()` is the one that
runs, once. `dispose()`, `[Symbol.dispose]`, `using` and `DisposableStack` are
all in the ES2026 baseline. The host calls this one teardown method when it
drops the component; use `using` or `try`/`finally` for a resource that must be
released earlier.

`[Symbol.asyncDispose]` is not used, and neither is an `async` teardown: the
host never awaits, so only the part before the first `await` would run.

## Handlers

The host finds a handler by name and skips it when the component does not
provide it. Missing is the normal case, not an error. What the gear does then
depends on the handler:

| Handler | When the component does not provide it |
| --- | --- |
| `create` | The module namespace itself is the handler object. |
| `translate` | No candidates; the next translator is asked. |
| `filter` | The upstream translation passes through unchanged. |
| `tagsMatch` | The schema's `<namespace>/tags` list decides; with no list, every segment. |
| `process` | `"noop"`: the key goes on to later processors. |
| `segment` | The segmentor chain continues. |
| `dispose` / `[Symbol.dispose]` | Nothing is released on the host's behalf. |

A property whose value is not a function counts as missing. That makes a
misspelling silent: the gear behaves as if the handler were never written. To
make it visible, the plugin lists the handlers each component provides when the
component is loaded:

```
js: 'drop_short_filter' provides: filter, tagsMatch
```

A component that provides none logs a warning instead, because it cannot do
anything. Anything on the handler object beyond these names is instance state
and is never called by the host.

## What a factory receives

```js
{
  engine: Engine,               // owns this component; see "rime module"
  name: "luna_pinyin/date",     // the module identity; log label and type
  namespace: "luna_date",       // the config section; the alias or the identity
  kind: "translator",           // translator, filter, segmentor or processor
}
```

A prescription may carry a second name after `@`, as in
`js_filter@search@radical_pinyin`. The first name is the module; the second is
the instance alias, and it is what `namespace` holds. The host passes it
verbatim. Without a second name, `namespace` is the module identity.

`name` names the module; `namespace` names the config section. A component that
reads its own settings builds the key from `namespace`:

```js
export function create({ engine, namespace }) {
    const config = engine.schema.config;
    const prefix = config.getString(`${namespace}/prefix`) ?? "=";
}
```

With no alias the two are equal. With an alias two instances of one module can
keep separate settings while sharing the module and its top-level state.

Everything else hangs off the engine, which carries `engine.context`,
`engine.schema` and `engine.shared`. There are no aliases for the first two:
one handle, one way to reach the rest. `engine.shared` is an object with no
prototype, scoped to that engine, for the state its components need to share. It
lives while any component of the engine does and is never persisted:

```js
// One component writes; another reads.
engine.shared.superEnglish = { upper: new Set() };
```

```js
export function create({ engine, name }) {
  const { context, schema } = engine;
  const enabled = schema.config.getBool(name + "/enabled");
  ...
}
```

The object is created per component, so two components never share it. They do
share the JavaScript context itself; see "State and lifetime".

## Logging

`console` is a global and writes to rime's log, not to stdout, so it behaves
the same under a daemon as in a terminal:

| Method | Log level |
| --- | --- |
| `console.debug`, `console.info`, `console.log` | INFO |
| `console.warn` | WARNING |
| `console.error` | ERROR |

Arguments are joined with spaces. Strings are shown as they are and other
values as JSON, so `{ a: 1 }` reads as `{"a":1}`. A value JSON cannot represent
(a cycle, a `toJSON` that throws) falls back to the value's own string form,
which for a plain object is `[object Object]`. A value with no string form at
all, such as a `Symbol`, prints as `<unprintable value>`. An `Error` prints its
message followed by its stack. Each line carries the component name, which
identifies the source when several components log:

```
js: 'date_translator': unexpected input "2000-13-01"
```

Calling a console method returns `undefined`, including for a value that cannot
be formatted, so a stray value in a debug line cannot break a component. It is
synchronous and writes one log record per call: do not call it from a loop over
candidates.

`std.printf` is also available after `import * as std from "std"`, but it
writes to stdout, which a daemon usually discards. Use `console`.

## Candidates

A candidate that comes from rime — a filter's upstream, or one a script yields
back — is a **view** of rime's object. A candidate a script creates is a
string or a plain object.

### Views

A view carries the candidate's identity, not a copy of its fields. Its fields
are prototype getters, so reading, destructuring and `JSON.stringify` work,
while `Object.keys(view)` is empty and `for (const key in view)` visits nothing:

```js
const { text, comment } = candidate;   // fine
const copy = { ...candidate };         // {}, and yielding it fails
```

Yielding `{ ...candidate }` produces a candidate without `text`, which ends the
round with a message naming the fix. Use `with()` instead:

```js
// Same candidate, one field changed. The result keeps the identity, so rime
// still knows which dictionary entry it came from.
yield candidate.with({ comment: "old" });
```

`with()` returns a new view with the same identity and the given fields
overridden. It accepts `text`, `comment`, `type`, `preedit` and `quality`. `start` and
`end` are the range the candidate was found at; passing one to `with()` is an
error rather than a silent detach from what the candidate learns into.

`type` is the candidate's current kind, and it is what rime reads to decide
behaviour (auto-selection, punctuation, completion). A filter may set it the way
rime's own `simplifier` does. `source` is the kind the candidate was produced
with, before any relabel, and is read-only:

```js
candidate.with({ type: "hint" }).source === "table"   // if it began as one
```

`genuine` unwraps any shadow a filter added and returns the candidate rime would
learn into; a plain candidate is its own genuine. `source` and `genuine` are view
properties only. A candidate that crossed a serialisation boundary is a copy,
and a copy has no provenance.

A view is valid during the call that produced it and, for a candidate read from
a translation, as long as that translation. Using one later throws instead of
reading freed state. Anything that crossed a serialisation boundary — a JSON
round trip, a hand-built object — is plain data: it becomes a new candidate and
is not learned. One rule: **identity lives in the object, a copy is data.**

Views are frozen, so `candidate.comment = "x"` throws.

### Plain candidates

```js
yield "拼";
yield {
  text: "拼",
  comment: "pīn",          // optional
  preedit: "pin",          // optional
  quality: 100000,         // optional, higher sorts first
  type: "completion",      // optional, defaults to the component identity
  start, end,              // optional, default to the segment's range
};
```

The fields of a view and of a plain object:

| Field | Type | Notes |
| --- | --- | --- |
| `text` | string | required on a plain object |
| `comment` | string | optional |
| `preedit` | string | optional |
| `quality` | number | higher wins |
| `type` | string | the kind, and what rime acts on |
| `start`, `end` | number | range in the input, as JavaScript string indices |
| `syllables` | array of `{ start, end }`, or `null` | view only; the syllable boundaries rime computed for this candidate |
| `source` | string | view only; the kind it was produced with |
| `genuine` | candidate view | view only; the candidate under any shadow |

`syllables` is a copy, not rime's object: each entry is a half-open range in
`context.input` indices, the same coordinate system as `start`, `end` and the
segment ranges. A candidate that is not a rime phrase has one span covering its
range; `null` means rime has no syllabifier for it, so the boundaries are
unknown rather than empty.

## Translators

```js
export function create() {
  return {
    *translate(input, segment) {
      if (input !== "date") return;
      yield { text: "2026-01-01", comment: "date" };
    },
  };
}
```

- `input` is the text of the segment being translated.
- `segment` is the current segment as a writable view; see "The current
  segment".
- The return value is any iterable of candidates or plain strings. It is
  consumed lazily, one candidate at a time, so a generator is the natural shape
  and a large result set is never materialised.
- Returning `undefined`, or yielding nothing, means "no candidates"; the next
  translator gets its turn.
- The iterable is closed when rime stops reading it early, which is routine: a
  menu page is full, or a filter short-circuits. A generator then runs its
  `finally` blocks and disposes its `using` bindings, exactly as a `for...of`
  loop that breaks would. Cleanup therefore does not wait for the engine to
  collect the script object.

## Filters

```js
export function create() {
  return {
    tagsMatch(segment) {
      return segment.hasTag("abc");
    },
    *filter(translation) {
      for (const candidate of translation) {
        if (candidate.text.length > 1) yield candidate;
      }
    },
  };
}
```

- `tagsMatch(segment)` is optional. Without it the schema's `<namespace>/tags`
  list decides, and a filter with no list applies to every segment. The list is
  read once, when the component is created.
- `filter(translation)` receives the upstream translation as an iterable of
  views. Reading it twice continues after the candidates already read, so a
  filter may look ahead, `break`, and pick up the rest in a second loop without
  losing or repeating anything.
- The return value is again an iterable of candidates or strings. Items that
  came from the upstream translation can be yielded back unchanged, which keeps
  their identity.
- If `filter` is missing or throws, the upstream translation passes through
  untouched — including the part the script had already read.
- Yielding nothing is a legitimate result: the filter drops every candidate.

## Processors

```js
export function create({ engine }) {
  const context = engine.context;
  return {
    process(key) {
      if (key.repr !== "F4") return "noop";
      const on = !context.getOption("simplified");
      context.setOption("simplified", on);
      return "accepted";
    },
  };
}
```

- `key` is a `KeyInfo`.
- The result is one of `"accepted"` (the key is consumed), `"rejected"` (it
  goes back to the system) or `"noop"` (later processors may handle it).
  Returning `undefined` means `"noop"`.
- Any other value is a script error: it is logged and treated as `"noop"`. The
  string form is deliberate, so a misspelled result is loud instead of silently
  changing behaviour.
- A processor may change the composition directly; those members are listed in
  "Context".

## Segmentors

```js
export function create() {
  return {
    segment(segmentation) {
      const match = /^\d{4}-\d{2}-\d{2}/.exec(segmentation.input);
      if (!match) return;
      return {
        segments: [{ start: 0, end: match[0].length, tags: ["date"] }],
      };
    },
  };
}
```

- `segmentation` is `{ input, segments, segment, currentStart, currentEnd }`,
  where `segments` is an array of segment views and `segment` is the last one.
- Returning `undefined` means "nothing to say".
- Returning an object adds its `segments`. Each entry may set `start` (defaults
  to the current start position), `end` (defaults to `start`) and `tags`.
- The host rewinds the segmentation to each segment's `start` before adding it,
  which is what the built-in matchers do. It stops at the confirmed position, so
  a segment that starts earlier is not added rather than replacing text the user
  has already chosen. `forward()` and `trim()` are never needed in a script.
- `stop: true` (or returning `false`) ends the segmentor chain for this round;
  later segmentors do not see it. Rime stops as soon as the segment boundary
  advances, so most segmentors never need this.

## The current segment

`context.segment` is the segment of the current call, as a writable view. A
translator, filter and segmentor all receive the same view as an argument, so
either handle writes to the same segment.

| Member | Kind |
| --- | --- |
| `start`, `end`, `length`, `status`, `selectedIndex`, `prompt` | readable |
| `selectedCandidate` | the candidate at `selectedIndex`, an existing candidate view, or `null`; prepares the menu |
| `getCandidateAt(index)` | the candidate at `index`, an existing candidate view, or `null`; prepares the menu |
| `tags` | read-only array, freshly built |
| `hasTag(tag)`, `addTag(tag)`, `removeTag(tag)` | reads and edits the live tag set |
| `setPrompt(text)` | writes the segment's prompt |
| `setStatus(name)` | `"void"`, `"guess"`, `"selected"`, `"confirmed"` |

`selectedCandidate` is the candidate at `selectedIndex`, and `getCandidateAt()`
reads any index, both as live candidate views with the segment's lease. They
prepare the menu first, so they work on a segment no one has paged yet. They
return `null` when the segment has no menu, the index is past the last
candidate, or the segment is void. Use them to read the choice each earlier
segment made; `context.getSelectedCandidate()` still reads only the back
segment.

Writes go to what rime is holding, so they take effect for the rest of the
round. The view is a lease: valid during the call, and a later use throws.

`start`, `end`, `length`, `context.caretPos` and `context.confirmedPos` are
indices into the JavaScript string `context.input`, so they line up with
`.length`, `.slice()` and `.indexOf()`. rime stores UTF-8 byte offsets
internally; the host converts at the boundary. The same rule applies to
candidate ranges, `getPreedit()`, and the segments a segmentor describes.

Outside a call the getter returns the last segment of the composition, or
`null` when there is none.

## The composition view

`context.composition` is a read-only view of the live segmentation. It is for
scripts that need to walk every segment, ask whether the composition is empty,
or read the range rime is currently examining; it cannot replace the
composition or reach a segment's menu.

| Member | Kind |
| --- | --- |
| `segments` | array of live segment views |
| `back` | the last segment view, or `null` |
| `empty` | boolean |
| `currentStart`, `currentEnd` | JS string indices of the current range |
| `syllables` | array of `{ start, end }`, the union of the selected candidates' boundaries and the segment bounds |
| `hasFinishedComposition()` | boolean, rime's rule for a finished composition |

`back` and `empty` are properties; `hasFinishedComposition()` is a method, as
in rime. `segments` is the same array form as `context.segments`; the views are
live and are valid for the call that produced the composition view. They are
still the writable segment views described above; only the composition object
itself is read-only.
`context.confirmedPos` remains the place to read the accepted prefix.

`syllables` is the flat union, in order: a segment with a selected rime phrase
contributes that phrase's boundaries, and every segment contributes its own
bounds. It is the same set librime-lua's `Composition:spans()` builds, and it
is what a partial commit needs to cut the input at the Nth syllable. The array
is a copy; a script never holds rime's `Spans` or `Phrase`.

## Data objects

`KeyInfo` is a plain object built for the duration of the call:

```js
KeyInfo = {
  repr,                         // e.g. "F4", "Shift+space"
  keycode, modifier,            // raw values from rime; modifier is a bitmask
  shift, ctrl, alt, caps, super, release,   // booleans
}
```

`KeyModifier` names the bits in `modifier`:

| Flag | Value | Meaning |
| --- | --- | --- |
| `Shift` | `1` | Shift |
| `Lock` | `2` | Caps Lock; the same bit as `key.caps` |
| `Control` | `4` | Control |
| `Alt` | `8` | Alt |
| `Super` | `67108864` | Super (`1 << 26`) |
| `Hyper` | `134217728` | Hyper (`1 << 27`) |
| `Meta` | `268435456` | Meta (`1 << 28`) |
| `Release` | `1073741824` | key-release event (`1 << 30`) |

The object is frozen and its values are the same in both build modes.

`getPreedit()` and `getCandidatePreview()` return plain objects:

```js
{ text, caretPos, selStart, selEnd }
{ textBeforeSelection, selectedText, textAfterSelection }
```

## `rime` module

```js
import { Context, Config, Schema, Engine } from "rime";
```

The constructors exist so `instanceof` works; none of these types can be built
from a script, because the host owns every instance. The module also exports
`Candidate`, `Segment`, `Composition`, `Subscription`, `Reverse`, `Store`, `Processor`,
`Translator`, `Dictionary`, `UserDictionary` and `Projection` the same way, and:

| Export | Type | Meaning |
| --- | --- | --- |
| `apiVersion` | number | the contract revision described here; currently `2` |
| `version` | string | librime's version |
| `userDataDir`, `sharedDataDir` | string | the directories rime is using |
| `userId`, `syncDir` | string | the user id and sync directory rime is using |
| `distribution` | `{ name, codeName, version }` | the running distribution |
| `KeyModifier` | `{ Shift, Lock, Control, Alt, Super, Hyper, Meta, Release }` | rime's modifier bits for `KeyInfo.modifier` |
| `parseKey(text)` | `KeyInfo` or `null` | parses a key name the way rime does |
| `parseSequence(text)` | `KeyInfo[]` or `null` | parses a key sequence the way rime does |
| `reverse(name)` | `Reverse` | opens a reverse lookup dictionary |
| `reverseFile(file)` | `Reverse` | opens a reverse lookup dictionary from a data file |
| `store(name)` | `Store` | opens a small persistent store for this component's own state |
| `dictionary(name)` / `dictionary(engine, { namespace })` | `Dictionary` | opens a compiled static dictionary |
| `userDictionary(name)` / `userDictionary(engine, { namespace })` | `UserDictionary` | opens the user dictionary for learning and lookup |
| `projection(rules)` | `Projection` | compiles a list of spelling-algebra rules |

For wall-clock milliseconds, use `Date.now()`; the module does not wrap it.

`parseKey` is what a component uses to compare an incoming key against a key
written in a schema, such as a `key_binder` `accept`. Rime owns the key names,
so `parseKey("`")` and `parseKey("grave")` give the same key, and comparing
`keycode` and `modifier` is exact:

```js
const wanted = parseKey(binding.accept);   // "Control+j", "space", "`", ...
if (wanted && key.keycode === wanted.keycode &&
    key.modifier === wanted.modifier) { /* ... */ }
```

For a flag test rather than an exact chord, mask the bit:

```js
if ((key.modifier & KeyModifier.Control) !== 0) { /* Ctrl is held */ }
```

`repr` is rime's canonical spelling, which is not always what the schema wrote:
the backtick comes back as `grave`. Compare the numbers, not the text.

`parseSequence` reads the syntax a schema writes in `send_sequence`, so a
component that forwards keys needs no parser of its own:

```js
const keys = parseSequence("{Up}a{Control+j}");   // three KeyInfo objects
for (const one of keys) engine.processKey(one.repr);
```

### `Schema`

| Member | Type |
| --- | --- |
| `schemaId`, `schemaName` | string |
| `selectKeys` | string, writable; assigns rime's selection keys |
| `pageSize`, `pageDownCycle` | number |
| `config` | `Config` |

### `Config`

`path` is a slash-separated path such as `"menu/page_size"`.

| Method | Result |
| --- | --- |
| `get(path)` | the value as data: boolean, number, string, array, object, `null`, or `undefined` for an absent path |
| `set(path, value)` | boolean; writes a boolean, number, string, array, object or `null` |
| `getBool(path)`, `getInt(path)`, `getDouble(path)`, `getString(path)` | value or `undefined` |
| `getListSize(path)` | number |
| `isNull(path)`, `isValue(path)`, `isList(path)`, `isMap(path)` | boolean |
| `setBool(path, v)`, `setInt(path, v)`, `setDouble(path, v)`, `setString(path, v)` | boolean |

Scalars are converted on the way out: `true` and `false` become booleans, a
number stays a number, and anything else is a string. `"0012"` keeps its
leading zeroes and stays a string. An empty value reads as `null`; a list reads
as an array and a map as an object, recursively. A key name or sequence stored
as a bare number therefore arrives as a number, so read a field with
`getString` when its exact text matters.

A list entry is named `@0`, `@1`, … as rime's own paths do, and rime's typed
getters accept only that spelling. `get()` also takes a bare integer, which is
what a script author reaching for an array writes:

```js
config.getString("key_binder/bindings/@0/accept");  // the canonical form
config.get("key_binder/bindings/0/accept");         // the same entry
```

A list of maps reads in one call. This is the shape of
`key_binder/bindings` and of the switch list:

```js
const bindings = config.get("key_binder/bindings");   // an array of maps
const accept = config.getString("key_binder/bindings/@0/accept");
```

Map entries are enumerated through rime's C API, which walks the same config
tree inside librime. The C++ iterator is not exported from a shared build, so a
direct walk would not link on Windows.

Writes change the loaded config in memory. Writing it back to disk is not
exposed: the deploy step that would make that meaningful belongs to rime, not
to a script, and a component has no way to ask for it.

### `Context`

Properties, read on each access:

| Property | Type |
| --- | --- |
| `input` | string, the whole composition input |
| `caretPos` | number |
| `confirmedPos` | number, where the accepted prefix ends |
| `segments` | array of segment views |
| `segment` | the current or last segment view, or `null` |
| `composition` | read-only view of the whole composition |
| `commitHistory` | array of `{ type, text }`, oldest first, at most 20 |
| `options`, `properties` | read-only objects, copied |

Methods that read:

| Method | Result |
| --- | --- |
| `getCommitText()`, `getScriptText()` | string |
| `getPreedit()` | `{ text, caretPos, selStart, selEnd }` |
| `getCandidatePreview()` | `{ textBeforeSelection, selectedText, textAfterSelection }` |
| `getSelectedCandidate()` | a plain candidate object, or `null` |
| `isComposing()`, `hasMenu()` | boolean |
| `getOption(name)` | boolean |
| `getProperty(name)` | string |

The current segment's candidates are read through
`context.segment.getCandidateAt(index)`; the finished-composition predicate is
`context.composition.hasFinishedComposition()`. Both live on the view that owns
the data, as they do in rime.

`confirmedPos` is where the still-editable input begins: the end of the last
segment whose `status` is `selected` or `confirmed`, or `0` when there is none.
It is rime's own `Segmentation::GetConfirmedPosition`, so a loop over
`segments` finds the same number:

```js
let confirmed = 0;
for (const segment of context.segments) {
    if (segment.status !== "guess" && segment.status !== "void") {
        confirmed = segment.end;
    }
}
// confirmed === context.confirmedPos
```

A processor can put a `confirmed` segment back to `selected` with
`segment.setStatus("selected")` before rime's own editor decides the
composition is finished. That is how a schema keeps a just-built sentence
re-editable; `sample/js/confirmed_prefix.js` is the whole of it.

`reopenPreviousSegment()` is a different thing: it reopens the trailing
zero-length segment rime keeps for pending input.

Composition actions, callable from any entry point:

| Method | Result | Notes |
| --- | --- | --- |
| `commit()` | boolean | |
| `pushInput(text)`, `popInput(count = 1)`, `deleteInput(count = 1)` | boolean | |
| `clear()` | nothing | |
| `select(index)`, `highlight(index)` | boolean | |
| `deleteCandidate(index)` | boolean | false when there is no candidate at that index; otherwise only updates the selection and fires the delete signal |
| `confirmCurrentSelection()`, `deleteCurrentSelection()` | boolean | the delete form answers false when the selection has no candidate |
| `beginEditing()` | nothing | |
| `clearTransientOptions()` | nothing | |
| `setOption(name, on)`, `setProperty(name, value)` | nothing | may recompose |

These re-run the filters and may start a new round, which is why they are
grouped apart from the plain input edits.

Processor or option/property callback — calling one from a translator, filter
or segmentor throws
`"<name> is only available to a processor or an option/property callback"`:

| Method | Result | Notes |
| --- | --- | --- |
| `refreshNonConfirmedComposition()` | boolean | recomposes synchronously |
| `clearNonConfirmedComposition()` | boolean | drops the unconfirmed segments |

A filter must not recompose the round it is filtering. An option or property
callback may call `refreshNonConfirmedComposition` once to make the menu follow
a new option; Wanxiang's `charset_filter` is that case. An `update` callback runs
inside `Compose` and is not such a boundary.

Processor only — calling one from another entry point throws
`"<name> is only available to a processor"`:

| Method | Result |
| --- | --- |
| `setCaretPos(pos)` | nothing |
| `setInput(text)` | nothing |
| `clearPreviousSegment()` | nothing |
| `reopenPreviousSegment()` | nothing |
| `reopenPreviousSelection()` | nothing |
| `abortComposition()` | nothing |

These are the remaining actions on rime's `update_notifier_`; no ported
component has needed them outside a processor.

Events subscribe with `on(name, callback)` and return a subscription:

```js
const subscription = context.on("commit", () => { /* ... */ });
subscription.off();
```

| Event | Callback argument |
| --- | --- |
| `commit`, `update`, `select`, `delete`, `abort` | none |
| `optionUpdate`, `propertyUpdate` | the option or property name |
| `unhandledKey` | `KeyInfo` |

`ContextEventMap` gives each event its callback signature, and `ContextEvent`
is its key union. Both are type-only exports: at runtime an event is still a
string. They let a helper keep the payload type of the event it subscribes to:

```ts
import type { Context, ContextEvent, ContextEventMap } from "rime";

function once<E extends ContextEvent>(
  context: Context,
  event: E,
  callback: ContextEventMap[E],
) {
  const subscription = context.on(event, callback);
  // release it later
  return subscription;
}
```

A subscription is dropped when the component is destroyed, whether or not
`off()` was called. It may be made in `create()` or in any handler, including
one that runs while a translation is being read. An unknown event name throws.
A callback that throws is logged and swallowed: rime calls it from its own C++
stack, which a script must not unwind. The `update` callback runs during
`Compose`, so treat it as re-entrant. There is no `Connection`, and no way to
subscribe outside a component.

### `Engine`

| Member | Result |
| --- | --- |
| `context`, `schema`, `shared` | the engine's context, schema and the object its components share |
| `applySchema(id)` | switches to another schema |
| `commitText(text)` | commits text directly |
| `processKey(repr)` | boolean, feeds a key back into the engine |
| `processor(name, { namespace })` | `Processor`: rime's own processor `name`, bound to this schema and namespace |
| `translator(name, { namespace })` | `Translator`: rime's own translator `name`, bound to this schema and namespace |

A key fed back this way goes through the processor chain again, this processor
included, so a component that sends keys must ignore its own while it does:

```js
let sending = false;
process(key) {
    if (sending) return "noop";
    sending = true;
    try { engine.processKey("Down"); } finally { sending = false; }
    return "accepted";
}
```

`processor(name)` composes a built-in processor by the name a schema would
use in `engine/processors`, such as `selector`, `ascii_composer` or `speller`.
It calls the factory's `Create(Ticket)`, so the component sees this schema and
the optional `namespace` (default `""`) as its name space. Hold it and call
`process(key)`; it is not registered in the engine's processor chain.

```js
const selector = engine.processor("selector");
schema.selectKeys = "12345";
const result = selector.process(parseKey("2"));  // "accepted"
```

This is for the few components whose value is a rule around rime's own key
handling; a port should not wrap a processor to rebuild what `Context` already
exposes.

### `Processor`

| Method | Result |
| --- | --- |
| `process(key)` | `"accepted"`, `"rejected"` or `"noop"` |

`key` is a `KeyInfo`, or its `repr` string such as `"Control+j"`. The call is
synchronous and may select, commit or edit the input; its effects are visible
immediately. `processor` returns a handle over a ticket for this schema, so the
native component reads the same config paths and options as it would in the
chain.

### `Translator`

| Method | Result |
| --- | --- |
| `query(input, segment?, limit?)` | `Candidate[]`, at most `limit` (default 1000) |

`translator(name)` composes a built-in translator by the name a schema would
use in `engine/translators`, such as `script_translator` or `table_translator`.
It calls the factory's `Create(Ticket)` with this schema and the optional
`namespace` (default `""`), so the translator reads `<namespace>/dictionary`,
its prism, packs, user dictionary and options exactly as it would in the chain.
Pass the live segment when the translator uses its start, end or tags:

```js
const custom = engine.translator("script_translator",
                                 { namespace: "custom_phrase" });
for (const candidate of custom.query(input, segment)) {
    yield candidate;
}
```

The result is a snapshot: every candidate is materialised before `query`
returns, and the views stay valid after the call. A later `query` does not
disturb them.

### `Reverse`

`reverse(name)` opens a reverse lookup dictionary from the schema's data
directory. It is a handle, not a snapshot:

| Method | Result |
| --- | --- |
| `lookup(text)` | the code rime stored for `text`, or `null` |
| `lookupStems(text)` | the stems rime stored for `text`, or `null` |

`reverseFile(file)` opens a reverse lookup dictionary that a schema ships as a
data file, such as rime-ice's `lua/lunar.db` or Wanxiang's
`lua/data/charset.reverse.bin`. A relative name is looked up in the user data
directory first and the shared one second; an absolute path is used as given.
Both factories throw when the file cannot be loaded.

### `Dictionary`

`dictionary(name)` opens `<name>.table.bin` and `<name>.prism.bin` from the
schema data directory. It is read-only, and it assumes the prism is named after
the dictionary.

`dictionary(engine, { namespace })` opens what the schema selects under that
namespace: `<namespace>/dictionary`, `<namespace>/prism` (default: the
dictionary) and `<namespace>/packs`. `namespace` defaults to `"translator"`, so
`dictionary(engine)` is the schema's translator dictionary. Use this form when
the schema gives the prism another name or loads packs.

```js
export function create({ engine }) {
    const dict = dictionary(engine, { namespace: "translator" });
    for (const entry of dict.lookup("ni hao", { predictive: true, limit: 20 })) {
        // entry: { text, comment, preedit, weight }
    }
}
```

### `UserDictionary`

`userDictionary(name)` opens the user dictionary that belongs to `name`. A
dictionary with a variant suffix, such as `luna_pinyin.simp`, uses the language
component before the dot, as rime does for `translator/dictionary`.

`userDictionary(engine, { namespace })` reads the user-dictionary keys the
schema puts under that namespace: `enable_user_dict` (default `true`),
`user_dict` (default: the language component of `dictionary`) and `db_class`
(default `userdb`). `namespace` defaults to `"translator"`. It throws when the
schema disables the user dictionary, so a port that treats learning as optional
should catch it.

It is a handle bound to the component that opened it: open it in `create()` and
use it from the handlers. The methods write through to the user database
immediately; they do not participate in the current composition's transaction.
Another handle for the same dictionary sees the write, and so does the next
process. Use the schema's own translator when a candidate should learn through
native learning.

| Method | Result |
| --- | --- |
| `lookup(code, { predictive, limit })` | an array of `{ text, comment, preedit, customCode, weight }` |
| `learn(entry, commits = 1)` | boolean; `entry` is `{ text, customCode }` |
| `forget(entry)` | boolean; removes one commit from `entry` |
| `reload()` | boolean; rebuilds the in-memory cache after an external sync |

`customCode` is the code rime should store, usually with the syllables
separated by spaces. It is required; the host does not guess it from the text.

`learn` and `forget` return `false` when the user database refuses the update,
for example when it is read-only. Opening a handle throws when the dictionary
cannot be loaded; a component that treats learning as optional should catch it.
The name form opens the default `userdb` class; the namespace form follows
`db_class`.

### `Projection`

`projection(rules)` compiles the spelling-algebra rules a schema would put in
a `spelling_algebra` list. `apply(text)` returns the transformed text, or
`null` when no rule applies.

```js
const p = projection(["xlit/ABCD/abcd/"]);
p.apply("ABC");   // "abc"
p.apply("123");   // null
```

### `Store`

`store(name)` opens a small persistent key/value store under the user data
directory for state that belongs to the component, not to rime's learning.
Values are JSON: everything `JSON.stringify` can represent. A value it cannot
represent, such as a function or a cycle, throws when it is set. `get()` and
`entries()` return fresh copies; changing one does not write the store.

Writing is immediate, so the next process sees the same entries. For data that
ships with the schema, use a compiled `dictionary` or `reverse`; for learned
words, use `userDictionary()`. A store keeps every value in memory and rewrites
one JSON file on each change, so it is not a place for a dictionary-sized table.
One store per name is shared by every handle in the process: a component that
opens it sees what another one wrote, which is how a processor and its filter
share learned data. It is a handle bound to the component that opened it: open
it in `create()` and use that handle from the handlers. A handle opened inside a
callback is leased to that call and expires with it. `name` is a plain file
name, not a path.

| Method | Result |
| --- | --- |
| `get(key)` | the parsed value, or `undefined` |
| `set(key, value)` | writes a JSON value |
| `delete(key)` | boolean, true when the key existed |
| `keys()` | the keys, without their values |
| `entries()` | a plain object of parsed values, with no prototype |
| `clear()` | removes every entry |

## Errors

A handler that throws does not break the engine. The host logs the message and
the script stack, then applies the neutral behaviour:

| Component | Fallback |
| --- | --- |
| translator | no candidates |
| filter | upstream translation passes through, including what was read |
| processor | `"noop"` |
| segmentor | continue with the segmentation unchanged |
| `tagsMatch` | `false`, so the filter does not apply |

A candidate that is neither a string nor an object, or that has no `text`,
aborts that translation for the rest of the round in the same way. A candidate
built by spreading a view hits exactly that case, and the message says so.

## State and lifetime

There is one JavaScript runtime per process, shared by every engine and
session. Two consequences:

- **Module top-level state is process-wide.** A `let` at module scope is shared
  by every schema and every user session in that process. Per-component state
  belongs in the `create` closure; state shared by the components of one engine
  belongs in `engine.shared`, which is dropped with the engine's last component
  and never written to disk.
- **Components live as long as the engine that created them.** They are
  destroyed on reload or shutdown, which is when `dispose()` runs.

`engine`, `engine.context`, `engine.schema`, `engine.schema.config` and any
candidate or segment view are leased. A handle to the engine or its parts is
valid while the component is alive; using one after `dispose()` throws
`"<name> is no longer live; it belonged to a component that has been
destroyed"` instead of reading freed memory. A view is narrower: it is valid
only for the call that produced it.

Calls into JavaScript are serialised by the host, and the engine's stack limit
is refreshed on every entry, so a script may call back into the engine (for
example `context.commit()`) without corrupting state.

Two environment variables bound the damage a script can do. Both are off by
default:

| Variable | Effect |
| --- | --- |
| `RIME_JS_TIMEOUT_MS` | aborts a call into JavaScript after this long |
| `RIME_JS_MEMORY_MB` | caps the runtime's heap |

Both are read once, when the runtime is created, and each must be a whole
positive integer. Anything else, including a negative value or a unit suffix,
is reported at WARNING and ignored, so a typo leaves the bound off with a line
in the log rather than silently changing what it means.
