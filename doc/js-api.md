# JavaScript component API

A JavaScript component is an ES module that rime loads when a schema names it.
This document is the contract: what the host passes in, what it expects back,
and what a script can rely on.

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

The component's name comes from the schema, e.g. `js_translator@date_translator`
names `date_translator`. That name is resolved in this order:

1. An absolute path, `./path` or `../path`, used as is.
2. `<user data>/js/<name>`
3. `<user data>/js/<name>.js`
4. `<user data>/js/<name>/index.js`
5. The same three forms under `<shared data>/js/`.
6. If nothing matches, the export called `<name>` in `rime.js`, taken from the
   user data directory first and then the shared one.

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

If the module exports `create`, it is called with the object described under
"What a factory receives" and its return value is the handler object;
otherwise the module namespace itself is the handler object. An export taken
from `rime.js` may also be a function, which is called the same way.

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
that runs, once. `Symbol.dispose` is there because the engine implements the
standard protocol; `dispose()` is the shorter name and the one used in the
examples. Inside a handler you can use `using` for your own resources: the host
only calls this one teardown method when it drops the component.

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
| `tagsMatch` | The schema's `<name>/tags` list decides; with no list, every segment. |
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

A factory is called with the two things the component cannot derive for itself:

```js
{
  engine: Engine,             // owns this component; see "rime module"
  name: "date_translator",    // the name from the schema
}
```

Everything else hangs off the engine, which carries `engine.context` and
`engine.schema`. There are no aliases for them, on purpose: one handle, one way
to reach the rest.

The common shape is to take what you need and drop the wrapper:

```js
export function create({ engine, name }) {
  const { context, schema } = engine;
  ...
}
```

`name` is the key of the component's own section in the schema config, so
`engine.schema.config.getBool(name + "/enabled")` reads what the schema wrote
under this component. A component that needs nothing can simply declare
`create()`.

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
- `segment` is a `SegmentInfo` (see "Data objects").
- The return value is any iterable of `CandidateSpec` or plain strings. It is
  consumed lazily, one candidate at a time, so a generator is the natural
  shape and a large result set is never materialised.
- Returning `undefined`, or yielding nothing, means "no candidates"; the next
  translator gets its turn.
- The iterable is closed when rime stops reading it early, which is routine:
  a menu page is full, or a filter short-circuits. A generator then runs its
  `finally` blocks and disposes its `using` bindings, exactly as a `for...of`
  loop that breaks would. Cleanup therefore does not wait for the engine to
  collect the script object.

`start` and `end` on a candidate default to the segment's own range, and `type`
defaults to the component's name space, so the common case needs only `text`.

## Filters

```js
export function create() {
  return {
    tagsMatch(segment) {
      return segment.tags.includes("abc");
    },
    *filter(translation, candidates) {
      for (const candidate of translation) {
        if (candidate.text.length > 1) yield candidate;
      }
    },
  };
}
```

- `tagsMatch(segment)` is optional. Without it the schema's `<name>/tags`
  list decides, and a filter with no list applies to every segment. The list
  is read once, when the component is created.
- `filter(translation, candidates)` receives the upstream translation as a
  lazy iterable produced by `for (const candidate of translation)`. It is
  single-pass: read it once.
- `candidates` is a read-only snapshot array of the candidates materialised so
  far. Mutating it changes nothing.
- The return value is again an iterable of `CandidateSpec` or strings. Items
  that came from the upstream translation can be yielded back unchanged.
- If `filter` is missing or throws, the upstream translation passes through
  untouched.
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
- Anything else, including `undefined`, is a script error: it is logged and
  treated as `"noop"`. The string form is deliberate — a misspelled result is
  loud instead of silently changing behaviour.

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

- `segmentation` is a `SegmentationInfo`: the input and the segments found so
  far.
- Returning `undefined` means "nothing to say".
- Returning an object adds its `segments`. Each entry is a `SegmentSpec`;
  `start` defaults to the current start position, `end` to `start`.
- The host rewinds the segmentation to each segment's `start` before adding it,
  which is what the built-in matchers do. `forward()` and `trim()` are never
  needed in a script.
- `stop: true` (or returning `false`) ends the segmentor chain for this round;
  later segmentors do not see it. Note that rime stops as soon as the segment
  boundary advances, so most segmentors never need this.

## Data objects

All of these are plain objects built for the duration of the call. Writing to
them has no effect on the composition; use the `Context` methods for that.

```js
SegmentInfo = {
  start, end, length,           // numbers
  tags,                         // string[]
  status,                       // "void" | "guess" | "selected" | "confirmed"
  selectedIndex,
  prompt,
}

SegmentationInfo = {
  input,                        // whole composition input
  segments,                     // SegmentInfo[]
  currentStart, currentEnd,
}

CandidateSpec = {
  text,                         // required unless the item is a plain string
  comment, preedit,
  quality,                      // number, higher sorts first
  type, start, end,
}

KeyInfo = {
  repr,                         // e.g. "F4", "Shift+space"
  keycode, modifier,            // raw values from rime
  shift, ctrl, alt, caps, super, release,   // booleans
}
```

A `CandidateSpec` handed to a script carries all fields. The host fills `start`,
`end` and `type` for any field the script omits on the way back.

## `rime` module

```js
import { Context, Config, Schema, Engine } from "rime";
```

The constructors exist so `instanceof` works; none of these types can be built
from a script, because the host owns every instance.

### `Schema`

Own properties, read when the wrapper is created:

| Property | Type |
| --- | --- |
| `schemaId`, `schemaName`, `selectKeys` | string |
| `pageSize` | number |
| `config` | `Config` |

### `Config`

`path` is a slash-separated path such as `"menu/page_size"`. Getters return
`undefined` when the path is absent, so "missing" stays distinguishable from a
default value.

| Method | Result |
| --- | --- |
| `getBool(path)`, `getInt(path)`, `getDouble(path)`, `getString(path)` | value or `undefined` |
| `getListSize(path)` | number |
| `isNull(path)`, `isValue(path)`, `isList(path)`, `isMap(path)` | boolean |
| `setBool(path, v)`, `setInt(path, v)`, `setDouble(path, v)`, `setString(path, v)` | boolean |

The setters change the loaded config in memory. Writing it back to disk is not
exposed, deliberately: a script must not be able to overwrite a user's files.

### `Context`

| Method | Result |
| --- | --- |
| `commit()` | boolean |
| `getCommitText()` | string |
| `isComposing()`, `hasMenu()` | boolean |
| `getPreedit()` | `{ text, caretPos, selStart, selEnd }` |
| `getSelectedCandidate()` | `CandidateSpec` or `null` |
| `pushInput(text)`, `popInput(count = 1)`, `deleteInput(count = 1)` | boolean |
| `clear()` | nothing |
| `select(index)`, `highlight(index)` | boolean |
| `confirmCurrentSelection()`, `deleteCurrentSelection()`, `reopenPreviousSelection()` | boolean |
| `getOption(name)` | boolean |
| `setOption(name, value)` | nothing |
| `getProperty(name)` | string |
| `setProperty(name, value)` | nothing |

### `Engine`

| Member | Result |
| --- | --- |
| `context`, `schema` | the engine's context and schema |
| `commitText(text)` | commits text directly |
| `processKey(repr)` | boolean, feeds a key back into the engine |

## Errors

A handler that throws does not break the engine. The host logs the message and
the script stack, then applies the neutral behaviour:

| Component | Fallback |
| --- | --- |
| translator | no candidates |
| filter | upstream translation passes through |
| processor | `"noop"` |
| segmentor | continue with the segmentation unchanged |
| `tagsMatch` | `false`, so the filter does not apply |

A candidate that is neither a string nor an object, or that has no `text`,
aborts that translation for the rest of the round in the same way.

## State and lifetime

There is one JavaScript runtime per process, shared by every engine and
session. Two consequences:

- **Module top-level state is process-wide.** A `let` at module scope is shared
  by every schema and every user session in that process. Per-component state
  belongs in the `create` closure.
- **Components live as long as the engine that created them.** They are
  destroyed on reload or shutdown, which is when `dispose()` runs.

For the same reason, an `engine` (and the `context` and `schema` reached
through it) is only valid while its component is alive. Keep the one you were
given in your closure; do not store it in module-level state for a later
component to use, because the native engine behind it may already be destroyed
and such a call reads freed memory instead of failing cleanly.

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
