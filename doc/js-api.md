# JavaScript component API

A JavaScript component is an ES module that rime loads when a schema names it.
This document is the contract: what the host passes in, what it expects back,
and what a script can rely on. It describes API version 2, which `rime.apiVersion`
reports.

## Runtime baseline

The plugin embeds quickjs-ng with the standard library modules compiled in.
`std` and `os` are registered, and are imported rather than globals:

```js
import * as std from "std";
```

A `console` object is always available as a global; see "Logging".

The engine is a compact implementation, not a browser or Node. What is
deliberately absent:

| Feature | Consequence |
| --- | --- |
| `Intl` | No locale-aware formatting. Use `Date` plus your own helpers. |
| `Temporal` | Not available yet; `Date` is the only date type. |
| `structuredClone` | Deep-copy with `JSON.parse(JSON.stringify(value))`. |
| `AbortController` | Cancellation is not observable from a script. |

`Intl` and `Temporal` are being ported upstream
([quickjs-ng#1150](https://github.com/quickjs-ng/quickjs/issues/1150)), so both
may arrive without any change to a script. Temporal is worth waiting for rather
than working around, but it does not replace helpers: it fixes date arithmetic,
time zones and calendar systems, while localised strings remain Intl's job.
Either way `2026年12月7日` comes from code such as
[sample/js/utils/date.js](../sample/js/utils/date.js).

Modules, classes, generators, `async` functions, `Promise`, `WeakRef` and
`FinalizationRegistry` are all supported by the language. Explicit resource
management is available too: `Symbol.dispose`, `DisposableStack` and the
`using` declaration work in your own code. The host, however, never drains the
engine's job queue and never awaits a handler result, so a `Promise` returned
from a handler is not resolved, `async` handlers do not work and `await using`
is useless. Write handlers as synchronous functions or generators.

## Loading a component

A schema names a component as `<class>@<specifier>`, e.g.
`js_translator@date_translator`. Two notions are kept apart:

- the **specifier** is what the schema wrote, and may be a path or a name;
- the **identity** is a clean name derived from it, and is what a script sees
  as `name`, what config keys are built from, and what a candidate's `type`
  defaults to.

The specifier is resolved in this order:

1. An absolute path, used as is.
2. `./path` or `../path`: that file if it exists; otherwise the search roots.
3. `<user data>/js/<specifier>`, then the same with `.js`, then `/index.js`.
4. The same three forms under `<shared data>/js/`.
5. If no file matches, the export called `<specifier>` in `rime.js`, taken from
   the user data directory first and then the shared one.

The identity drops a leading `*`, then a leading `./`, then a trailing `.js`,
then a trailing `/index`. For `../…` or an absolute path only the file name is
kept, because a path that escapes the search root must not become a config key.

| Specifier | Identity | Config key | Default `type` |
| --- | --- | --- | --- |
| `date_translator` | `date_translator` | `date_translator/…` | `date_translator` |
| `*date_translator` | `date_translator` | `date_translator/…` | `date_translator` |
| `sub/date` | `sub/date` | `sub/date/…` | `sub/date` |
| `./date.js` | `date` | `date/…` | `date` |
| `./sub/index.js` | `sub` | `sub/…` | `sub` |
| `../shared/date.js` | `date` | `date/…` | `date` |

`*` is accepted only because a ported Lua config carries it. It changes
nothing, and the first use per component is logged so the user learns it is not
needed:

```
js: ignoring the '*' in '*date_translator'; it is a Lua convention and has no effect here
```

A relative import inside a module, such as `./utils/date.js`, is resolved
against the file that imports it. Module names are canonical, so two spellings
of one file, `./helper.js` and `./sub/../helper.js`, are one module and share
its state.

The module then provides the handlers in one of three shapes:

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
plugin shutdown). It must be idempotent, and it must not throw; a throw is
logged and swallowed so teardown always completes. Nothing in the host calls
into the component afterwards.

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

Both are accepted, and if a component defines both then `dispose()` is the one
that runs, once. Inside a handler you can use `using` for your own resources:
the host only calls this one teardown method when it drops the component.

`[Symbol.asyncDispose]` is not used, and neither is an `async` teardown: the
host never awaits, so only the part before the first `await` would run.

## Handlers the host looks for

The host finds a handler by name and skips it when the component does not
provide it. Missing is the normal case, not an error, but what the gear then
does depends on the handler:

| Handler | When the component does not provide it |
| --- | --- |
| `create` | The module namespace itself is the handler object. |
| `translate` | No candidates; the next translator is asked. |
| `filter` | The upstream translation passes through unchanged. |
| `tagsMatch` | The schema's `<identity>/tags` list decides; with no list, every segment. |
| `process` | `"noop"`: the key goes on to later processors. |
| `segment` | The segmentor chain continues. |
| `dispose` / `[Symbol.dispose]` | Nothing is released on the host's behalf. |

A property whose value is not a function counts as missing. That makes a
misspelling silent: the gear behaves as if the handler were never written. To
make it visible, the plugin lists the handlers each component provides when
that component is loaded:

```
js: 'drop_short_filter' provides: filter, tagsMatch
```

A component that provides none logs a warning instead, because it cannot do
anything. Anything on the handler object beyond these names is instance state
and is never called by the host.

## What a factory receives

```js
{
  engine: Engine,             // owns this component; see "rime module"
  name: "date_translator",    // the identity
}
```

Everything else hangs off the engine, which carries `engine.context` and
`engine.schema`. There are no aliases for them, on purpose: one handle, one way
to reach the rest.

```js
export function create({ engine, name }) {
  const { context, schema } = engine;
  const enabled = schema.config.getBool(name + "/enabled");
  ...
}
```

The object is created per component, so two components never share it. What they
do share is the JavaScript context itself; see "State and lifetime".

## Logging

`console` is a global and writes to rime's log, not to stdout, so it behaves
the same under a daemon as in a terminal:

| Method | Log level |
| --- | --- |
| `console.debug`, `console.info`, `console.log` | INFO |
| `console.warn` | WARNING |
| `console.error` | ERROR |

Arguments are joined with spaces. Strings are shown as they are and other
values as JSON, so `{ a: 1 }` reads as `{"a":1}`; a value JSON cannot represent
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
writes to stdout, which a daemon usually discards. `console` is the channel to
use.

## Candidates

A candidate that comes from rime — the upstream of a filter, or one yielded from
it — is either a **view** or plain data.

A view carries the candidate's identity, not a copy of its fields. Its fields
are prototype getters, so reading, destructuring and `JSON.stringify` all work,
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

`with()` accepts `text`, `comment`, `type` and `preedit`. `start`, `end` and
`quality` belong to the origin segment; passing one is an error rather than a
silent detach from what the candidate learns into.

`type` is the candidate's current kind, and it is what rime reads to decide
behaviour (auto-selection, punctuation, completion), so a filter may set it the
way rime's own `simplifier` does. `source` is the kind the candidate was
produced with, before any relabel, and is read-only:

```js
candidate.with({ type: "hint" }).source === "table"   // if it began as one
```

`source` is a view property only. A candidate that crossed a serialisation
boundary is a copy, and a copy has no provenance.

A view lives as long as the call that produced it and, for a candidate read
from a translation, as long as that translation. Using one later throws instead
of reading freed state. Anything that crossed a serialisation boundary — a JSON
round trip, a hand-built object — is plain data: it becomes a new candidate and
is not learned. One rule: **identity lives in the object, a copy is data.**

Views are frozen, so `candidate.comment = "x"` throws.

A candidate a script creates itself is a string or a plain object:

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

The fields of a view, and of a plain object:

```js
{
  text, comment, preedit,   // strings
  quality,                  // number, higher wins
  type,                     // string; the kind, and what rime acts on
  start, end,               // numbers; range in the input
  source,                   // view only; the kind it was produced with
}
```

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
  consumed lazily, one candidate at a time, so a generator is the natural
  shape and a large result set is never materialised.
- Returning `undefined`, or yielding nothing, means "no candidates"; the next
  translator gets its turn.
- The iterable is closed when rime stops reading it early, which is routine:
  a menu page is full, or a filter short-circuits. A generator then runs its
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

- `tagsMatch(segment)` is optional. Without it the schema's `<identity>/tags`
  list decides, and a filter with no list applies to every segment. The list
  is read once, when the component is created.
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
  string form is deliberate — a misspelled result is loud instead of silently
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
  later segmentors do not see it. Note that rime stops as soon as the segment
  boundary advances, so most segmentors never need this.

## The current segment

`context.segment` is the segment of the current call, as a writable view. A
translator, filter and segmentor all receive the same view as an argument, so
either handle writes to the same segment.

| Member | Kind |
| --- | --- |
| `start`, `end`, `length`, `status`, `selectedIndex`, `prompt` | readable |
| `tags` | read-only array, freshly built |
| `hasTag(tag)`, `addTag(tag)`, `removeTag(tag)` | reads and edits the live tag set |
| `setPrompt(text)` | writes the segment's prompt |
| `setStatus(name)` | `"void"`, `"guess"`, `"selected"`, `"confirmed"` |

Writes go to what rime is holding, so they take effect for the rest of the
round. The view is a lease: valid during the call, and a later use throws.

`start`, `end`, `length` and `context.caretPos` are byte offsets into
`context.input`, as rime stores them. A JavaScript string's `.length` counts
UTF-16 units instead, so the two agree only for ASCII input.

Outside a call the getter returns the last segment of the composition, or
`null` when there is none.

## Data objects

`KeyInfo` is a plain object built for the duration of the call:

```js
KeyInfo = {
  repr,                         // e.g. "F4", "Shift+space"
  keycode, modifier,            // raw values from rime
  shift, ctrl, alt, caps, super, release,   // booleans
}
```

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
`Candidate`, `Segment` and `Subscription` the same way, and:

| Export | Type | Meaning |
| --- | --- | --- |
| `apiVersion` | number | the contract described here; currently `2` |
| `version` | string | librime's version |
| `userDataDir`, `sharedDataDir` | string | the directories rime is using |
| `parseKey(text)` | `KeyInfo` or `null` | parses a key name the way rime does |
| `parseSequence(text)` | `KeyInfo[]` or `null` | parses a key sequence the way rime does |

`parseKey` is what a component compares an incoming key against when the key
comes from a schema string, such as a `key_binder` `accept`. Rime owns the key
names, so `parseKey("`")` and `parseKey("grave")` give the same key, and
comparing `keycode` and `modifier` is exact:

```js
const wanted = parseKey(binding.accept);   // "Control+j", "space", "`", ...
if (wanted && key.keycode === wanted.keycode &&
    key.modifier === wanted.modifier) { /* ... */ }
```

`repr` on a `KeyInfo` is rime's canonical spelling, which is not always what the
schema wrote: the backtick comes back as `grave`. Compare the numbers, not the
text.

`parseSequence` reads the syntax a schema writes in `send_sequence`, so a
component that forwards keys does not need its own parser:

```js
const keys = parseSequence("{Up}a{Control+j}");   // three KeyInfo objects
for (const one of keys) engine.processKey(one.repr);
```

### `Schema`

| Member | Type |
| --- | --- |
| `schemaId`, `schemaName`, `selectKeys` | string |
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
number stays a number, and anything else is a string — `"0012"` keeps its
leading zeroes and stays a string. An empty value reads as `null`; a list reads
as an array and a map as an object, recursively. A key name or sequence that is
stored as a bare number therefore arrives as a number, so read a field with
`getString` when its exact text matters.

A list entry is named `@0`, `@1`, … as rime's own paths do, and rime's typed
getters accept only that spelling. `get()` also takes a bare integer, which is
what a script author reaching for an array writes:

```js
config.getString("key_binder/bindings/@0/accept");  // the canonical form
config.get("key_binder/bindings/0/accept");         // the same entry
```

A list of maps reads in one call. This is the standard shape of
`key_binder/bindings` and of the switch list:

```js
const bindings = config.get("key_binder/bindings");   // an array of maps
const accept = config.getString("key_binder/bindings/@0/accept");
```

Map entries are enumerated through rime's C API, which walks the same config
tree inside librime; the C++ iterator is not exported from a shared build, so a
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
| `commitHistory` | array of `{ type, text }`, oldest first, at most 20 |
| `options`, `properties` | read-only objects, copied |

Methods that read:

| Method | Result |
| --- | --- |
| `getCommitText()`, `getScriptText()` | string |
| `getPreedit()` | `{ text, caretPos, selStart, selEnd }` |
| `getCandidatePreview()` | `{ textBeforeSelection, selectedText, textAfterSelection }` |
| `getSelectedCandidate()` | a plain candidate object, or `null` |
| `isComposing()`, `hasMenu()`, `hasFinishedComposition()` | boolean |
| `getOption(name)` | boolean |
| `getProperty(name)` | string |

`confirmedPos` is where the still-editable input begins: the end of the last
segment whose `status` is `selected` or `confirmed`, or `0` when there is none.
It is rime's own `Segmentation::GetConfirmedPosition`, which a shared build
exports, so the same number is available to `segments` readers:

```js
let confirmed = 0;
for (const segment of context.segments) {
    if (segment.status !== "guess" && segment.status !== "void") {
        confirmed = segment.end;
    }
}
// confirmed === context.confirmedPos
```

The statuses are writable with `segment.setStatus(name)`, so a processor can put
a `confirmed` segment back to `selected` before rime's own editor decides the
composition is finished; that is how a schema keeps a just-built sentence
re-editable, and `sample/js/confirmed_prefix.js` is the whole of it.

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
| `refreshNonConfirmedComposition()`, `clearNonConfirmedComposition()` | boolean | may recompose |
| `setOption(name, on)`, `setProperty(name, value)` | nothing | may recompose |

These re-run the filters and may start a new round, which is why they are
grouped apart from the plain input edits.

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

They are the remaining actions on rime's `update_notifier_`, where no ported
component has shown a need outside a processor.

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

A subscription is dropped when the component is destroyed, whether or not
`off()` was called. It may be made in `create()` or in any handler, including
one that runs while a translation is being read. A callback that throws is
logged and swallowed: rime calls it from its own C++ stack, which a script must
not unwind. The `update` callback runs during `Compose`, so treat it as
re-entrant. There is no `Connection` and no way to subscribe outside a
component.

### `Engine`

| Member | Result |
| --- | --- |
| `context`, `schema` | the engine's context and schema |
| `commitText(text)` | commits text directly |
| `processKey(repr)` | boolean, feeds a key back into the engine |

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

`schemaId`, `schemaName`, `pageSize`, `selectKeys` and `pageDownCycle` are also
available on `engine.schema`.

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
  belongs in the `create` closure.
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
