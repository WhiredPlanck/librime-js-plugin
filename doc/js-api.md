# JavaScript component API

English | [简体中文](js-api.zh-CN.md)

A component is an ES module that the plugin loads when a schema names it. This
document defines API v2, the value of `rime.apiVersion`.
[`contrib/rime.d.ts`](../contrib/rime.d.ts) declares the same surface for
editors.

## Quick start

Export `create()`. The factory returns the handler object; `translate` is a
synchronous generator:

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

Enable it in a schema:

```yaml
- js_translator@date_translator
```

A stateless component can export its handler functions directly:

```js
export function translate(input, segment) { /* ... */ }
```

`rime.js` can hold several components as named exports. An export can be a
factory function or an object of handlers:

```js
export function date_translator({ engine }) {
  return { translate(input, segment) { /* ... */ } };
}
```

If the module exports `create`, the host calls it with the factory info and uses
the return value as the handler object. Otherwise the module namespace is the
handler object. A function export taken from `rime.js` is called the same way
as a factory.

## Runtime

The plugin embeds quickjs-ng and its standard library modules. `std` and `os`
must be imported rather than used as globals:

```js
import * as std from "std";
```

`console` is always available and writes to Rime's log.

The language baseline is ECMAScript 2026. Modules, classes, generators,
`Promise`, `WeakRef`, `FinalizationRegistry`, `Symbol.dispose`,
`DisposableStack` and `using` are in the baseline. Features standardised later
are not part of the contract even if the bundled engine implements them.

These APIs are absent from the current build:

| Feature | Current alternative |
| --- | --- |
| `Intl` | no locale-aware formatting; use `Date` and your own helpers |
| `Temporal` | not implemented in this build; `Date` is the only date type |
| `structuredClone` | the documented alternative is `JSON.parse(JSON.stringify(value))` |
| `AbortController` | cancellation is not observable from a script |

`Intl` is ECMA-402 and `Temporal` is ES2026, but this quickjs-ng build does not
implement them. A component that may run on another host should feature-detect
them and fall back to `Date`. `structuredClone` and `AbortController` are host
APIs, not ECMAScript language features. A date string such as `2026年12月7日`
can be built like [`sample/js/utils/date.js`](../sample/js/utils/date.js) until
`Temporal` is available.

The host never drains the engine's job queue and never awaits a handler result:

- handlers must be synchronous functions or generators;
- `async` handlers do not work;
- a `Promise` returned from a handler is not awaited.

## Module resolution and instance aliases

A schema declares a component as:

```text
<class>@<specifier>
```

The specifier can be a bare name, an explicit path, or `module@alias`.

### Bare names

A bare name is resolved in this order:

1. `<user data>/js/<schema id>/<specifier>`, then `.js`, then `/index.js`.
2. The same three forms under `<shared data>/js/`.
3. `<user data>/js/<specifier>`, then `.js`, then `/index.js`.
4. The same three forms under `<shared data>/js/`.

If no file matches, a bare name falls back to the export named `<specifier>` in
`rime.js`, checking user data first.

### Explicit paths

A path containing `/` is explicit. It is never schema-scoped and does not fall
back to `rime.js` exports:

- an absolute path is used as given;
- `./` and `../` resolve against the process directory first, then the JS
  roots;
- other paths resolve against the JS roots.

Relative imports inside a module resolve against the importing file:

```js
import { isoDate } from "./utils/date.js";
```

Module names are canonical. `./helper.js` and `./sub/../helper.js` are one
module and share its state.

### Identity and namespace

Resolution produces two names:

- **Module identity `name`**: the resolved path relative to the JS root. A
  schema file keeps the schema prefix, a flat file keeps its name, and an
  explicit path keeps its root-relative spelling without leading `./`, trailing
  `.js` or `/index`. A path escaping the root keeps only its file name. It is
  used for `create({ name })`, the default candidate `type` and the log label.
- **Config namespace `namespace`**: the explicit instance alias, or the
  identity when there is no alias. It is used for `create({ namespace })` and
  the config path prefix.

| Specifier in schema `luna_pinyin` | Resolved file | Identity (`name`) | Namespace |
| --- | --- | --- | --- |
| `date_translator` | `js/luna_pinyin/date_translator.js` | `luna_pinyin/date_translator` | same |
| `date_translator`, flat only | `js/date_translator.js` | `date_translator` | same |
| `other/date_translator` | `js/other/date_translator.js` | `other/date_translator` | same |
| `date_translator@luna_date` | `js/luna_pinyin/date_translator.js` | `luna_pinyin/date_translator` | `luna_date` |
| `./date.js` | `js/date.js` | `date` | same |

A second `@` fills Rime's alias slot and is passed through as the instance
alias. A literal `@` in a module path is not supported. `/` separates path
segments; a dot is part of a file name.

Lua's dotted `require` names, `*foo*bar` tables, leading `*` and the
`*T`/`*F`/`*P` role suffixes do not carry over. Remove them when porting a
schema; `kind` already states whether a component is a translator, filter,
segmentor or processor.

### Load failure

If a module fails to load or `create()` throws, the component is disabled. The
host logs the error and script stack once, and all later calls use the neutral
fallback for that handler.

## What a factory receives

```js
{
  engine: Engine,               // engine that owns this component
  name: "luna_pinyin/date",     // module identity, log label and default type
  namespace: "luna_date",       // config section: alias or identity
  kind: "translator",           // translator, filter, segmentor or processor
}
```

Build config keys from `namespace`:

```js
export function create({ engine, namespace }) {
    const config = engine.schema.config;
    const prefix = config.getString(`${namespace}/prefix`) ?? "=";
}
```

Without an alias, `name` and `namespace` are equal. Two instances of one module
can use different aliases for separate config while sharing module top-level
state.

`engine` carries `context`, `schema` and `shared`. The first two have no
alternate paths. `engine.shared` is a prototype-less object for state shared by
the components of one engine:

```js
engine.shared.superEnglish = { upper: new Set() };
```

It lives while any component of the engine does and is never persisted. The
factory info object itself is created per component.

## Handlers and defaults

The host looks up handlers by name. Handlers can be omitted: a missing handler
is not an error, and a non-function property is treated as missing too.

| Handler | When it is missing |
| --- | --- |
| `create` | the module namespace itself is the handler object |
| `translate` | no candidates; the next translator gets its turn |
| `filter` | the upstream translation passes through unchanged |
| `tagsMatch` | reads `<namespace>/tags`; with no list, matches every segment |
| `process` | `"noop"`; later processors may handle the key |
| `segment` | the segmentor chain continues |
| `dispose` / `[Symbol.dispose]` | the host releases nothing on its behalf |

A misspelled handler name is silently treated as missing. To make it visible,
the plugin logs the handlers each component provides when loading:

```text
js: 'drop_short_filter' provides: filter, tagsMatch
```

A component providing none logs a warning. Any other property on the handler
object is instance state and is never called by the host.

### Translator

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
- `segment` is the current segment as a writable view.
- The return value is any iterable of candidates or plain strings. The host
  consumes it lazily, so a generator is natural and large result sets are not
  materialised.
- Returning `undefined` or yielding nothing means "no candidates"; the next
  translator gets its turn.
- If a translator throws before yielding its first candidate, the host returns
  no candidates and the next translator gets its turn. If it throws after
  yielding, the candidates already served are kept and the translator stops;
  Rime does not fall back to another translator.
- Rime may stop reading early, for example when a menu page is full or a filter
  short-circuits. The iterable is closed then. A generator runs its `finally`
  blocks and disposes `using` bindings just as a broken `for...of` loop would.

### Filter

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

- `tagsMatch(segment)` is optional. Without it, `<namespace>/tags` decides; with
  no list, the filter applies to every segment. The list is read once, when the
  component is created.
- `filter(translation)` receives the upstream candidate views as an iterable.
- Reading it again continues after the candidates already read. A filter may
  look ahead, `break`, and pick up the rest in a second loop without losing or
  repeating anything.
- The return value is again an iterable of candidates or strings. Upstream
  items yielded back unchanged keep their identity.
- If `filter` is missing or throws, the upstream passes through untouched,
  including the part already read.
- Yielding nothing is legitimate: the filter drops every candidate.

### Processor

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

`key` is a `KeyInfo`. The return value is:

| Return value | Behaviour |
| --- | --- |
| `"accepted"` | the key is consumed |
| `"rejected"` | the key goes back to the system |
| `"noop"` | later processors may handle it |
| `undefined` | same as `"noop"` |

Any other value is a script error: it is logged and treated as `"noop"`. The
string form makes a misspelled result fail loudly instead of silently changing
behaviour.

### Segmentor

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

`segmentation` is `{ input, segments, segment, currentStart, currentEnd }`.
`segments` is an array of segment views and `segment` is the last one.

- Returning `undefined` means "nothing to add".
- Returning an object adds its `segments`. Each entry may set `start`, `end`
  and `tags`; `start` defaults to the current start, and `end` defaults to
  `start`.
- The host rewinds the segmentation to each segment's `start` before adding it,
  as built-in matchers do. It stops at the confirmed position, so a segment
  starting earlier is skipped and never replaces already chosen text. Scripts
  never need `forward()` or `trim()`.
- `stop: true` or returning `false` ends the segmentor chain for the round.
  Rime usually stops as soon as the segment boundary advances, so most
  segmentors never need this.

## Output and rewriting candidates

A candidate from Rime is a view. A candidate created by a script is a string or
plain object. Their identity and learning behaviour differ.

### Candidate views

A view represents Rime's candidate, not a copy of its fields. Fields are
prototype getters:

```js
const { text, comment } = candidate;   // works
const copy = { ...candidate };         // {}, and yielding it fails
```

- Destructuring and `JSON.stringify` work.
- `Object.keys(view)` is empty and `for...in` visits none of the fields.
- Views are frozen, so `candidate.comment = "x"` throws.
- Spreading yields a plain object without `text`, which ends the round with an
  error naming the fix.

Use `with()` to modify a field:

```js
yield candidate.with({ comment: "old" });
```

`with()` returns a new view with the same candidate identity and overrides only
the fields passed. It accepts:

- `text`
- `comment`
- `type`
- `preedit`
- `quality`
- `start`
- `end`

`start` and `end` are JavaScript string indices within `context.input`. They
move, extend or shrink the range Rime uses for menu ordering, segment closing
and commit placement. Values must be integers on character boundaries with
`0 <= start <= end <= context.input.length`; anything else throws. The check is
against the whole input, so a range may end past the current segment's end.
Rime's segment closing only trims a segment to a shorter candidate end and does
not enlarge it, so keep a range within the current segment when the candidate
must be selected. A range override changes only the outer view: Rime still
learns from and deletes the genuine candidate, so learning keeps the original
code and identity.
`genuine.start` and `genuine.end` remain the original range. The view's
`syllables` are clipped to the overridden range, while `genuine.syllables`
keeps the boundaries Rime computed. Range overrides do not change `text`,
`preedit` or any other field automatically.

```js
const shown = candidate.with({
  end: candidate.end + 1,    // cover the whole segment, including an aux code
  preedit: context.input,
});
```

Yielding a plain object with its own `start` and `end` still creates a new
candidate without the original identity.

`type` is the current behaviour label Rime reads for auto-selection,
punctuation, completion and similar decisions. `source` is the kind the
candidate was produced with, before any relabel, and is read-only:

```js
candidate.with({ type: "hint" }).source === "table"   // if it began as table
```

`genuine` unwraps any filter shadow and returns the candidate Rime would learn
from; a plain candidate is its own genuine. `source` and `genuine` exist only on
views. A JSON round trip or hand-built object has no provenance: yielding it
creates a new candidate that is not learned.

A candidate view returned by a native translator's `query()` or `iterate()`
also has `queryRange`: the `{ start, end }` half-open span in the input passed
to that call that produced the candidate, in JavaScript string indices into
the query string. It is not an index into `context.input` and may differ from
`start` and `end` when the query input is longer than the composition or the
queried segment starts later in the input. Candidate `start` and `end` are
still clamped to `context.input`, while `queryRange` describes what the native
translator consumed from its own query input. It is `null` on views that did
not come from a native query, or when the native range cannot be represented
on character boundaries within the query input.

`queryRange` is provenance, not presentation: `with()` preserves it even when
it overrides `start` or `end`, and `genuine` returns a view with the same
provenance. The query input and queried segment start are captured when the
query starts, so the range remains available after `query()` returns or an
iterator closes. `queryRange` is not part of `toJSON()` and cannot be set on a
plain candidate object. Use it with the query string to read consumed proxy or
auxiliary code and compute any penalty before calling
`candidate.with({ quality })`; `quality` is not adjusted automatically. It does
not change `syllables`, which always use `context.input` indices.

### Plain candidates

```js
yield "拼";
yield {
  text: "拼",
  comment: "pīn",          // optional
  preedit: "pin",          // optional
  quality: 100000,         // optional; higher sorts first
  type: "completion",      // optional; defaults to the component identity
  start, end,              // optional; default to the segment range
};
```

| Field | Type | Notes |
| --- | --- | --- |
| `text` | string | required on a plain object |
| `comment` | string | optional |
| `preedit` | string | optional |
| `quality` | number | higher wins |
| `type` | string | the kind, and what Rime acts on |
| `start`, `end` | number | range in the input, as JavaScript string indices |
| `syllables` | `{ start, end }[]` or `null` | view only; syllable boundaries Rime computed for this candidate |
| `source` | string | view only; the kind it was produced with |
| `genuine` | candidate view | view only; the candidate under any shadow |
| `queryRange` | `{ start, end }` or `null` | view only; half-open span in the native query input that produced the candidate |

`syllables` is a copy. Each entry is a half-open range in `context.input`
indices, the same coordinate system as `start`, `end` and segment ranges. A
candidate that is not a Rime phrase has one span covering its range; `null`
means Rime has no syllabifier for it, so the boundaries are unknown, not empty.
When `with()` changes the range, a phrase candidate's spans keep the original
interior boundaries, clipped to the new range; a non-phrase candidate gets one
span for the new range. `genuine.syllables` stays as Rime computed it.

### Learnable candidates

A script that produces its own words can make one learn through Rime's native
memory:

```js
import { userDictionary } from "rime";

export function create({ engine }) {
    const user = userDictionary(engine, { namespace: "english" });
    return {
        *translate(input) {
            yield user.candidate({
                text: input,
                customCode: `${input.toLowerCase()} `,
                preedit: input,
                type: "english",
            });
        },
    };
}
```

`userDictionary().candidate(spec)` returns an opaque, frozen output bound to
the handle's user dictionary language; it is not a candidate view and has no
readable fields. Yield it from a translator or filter. Rime turns it into a
native `Phrase`, so committing the segment learns the word through the normal
user-dictionary transaction, deleting the candidate removes it, Backspace
after commit can undo learning, and `private_mode` is honoured. A native
component with memory for that language must exist in the schema, such as the
schema's `table_translator` or `script_translator`; the user dictionary handle
alone does not register one. Use the `engine`/`namespace` form for the schema's
learning dictionary and keep the handle open in `create()`.

The spec has the same optional fields and defaults as a plain candidate, plus
the learning fields:

| Field | Type | Notes |
| --- | --- | --- |
| `text` | string | required |
| `customCode` | string | required and non-empty; Rime stores this code and adds a trailing space if needed |
| `comment`, `preedit`, `type` | string | optional |
| `quality` | number | optional |
| `weight` | number | optional; `DictEntry::weight`, defaults to `0` |
| `commitCount` | number | optional non-negative integer; entry commit count, defaults to `0` |
| `start`, `end` | number | optional; JavaScript string indices in `context.input` |

`table_translator` stores `customCode` directly. `script_translator` does not use
per-element custom codes; it learns through an aggregate syllable code. For that
translator, `customCode` must be space-separated syllables present in the schema
dictionary; the plugin encodes them into the dictionary's syllable ids.
A code with an unknown syllable leaves the aggregate code empty and does not
learn.

Spreading or serialising the output gives `{}` and yielding that copy fails
candidate conversion. Yield the value itself. Once yielded, downstream filters
receive a normal candidate view; `candidate.with()` may change its presentation
while preserving the genuine phrase and its learning data.

### Native phrase candidates

`dictionary(engine, { namespace }).candidate(spec)` and
`dictionary(name).candidate(spec)` build the same opaque candidate output as
`userDictionary().candidate(spec)`, but bound to the dictionary's language.
Yield it from a translator or filter to produce a native `Phrase` without
learning it by default; a schema memory component may still learn it on commit.

- With the `engine`/`namespace` form, the phrase language follows Rime's
  `Memory` resolution: `<namespace>/user_dict` when `<namespace>/enable_user_dict`
  is true (the default), otherwise the language component of
  `<namespace>/dictionary` (the part before the first dot).
- With the `name` form, the language is the component of `name` before the
  first dot.
- Provide `text` and at least one of `spellings` or `customCode`.
- `spellings` is an array of canonical dictionary syllables. Every element must
  be a non-empty string without whitespace and must exist in the dictionary;
  the host encodes the spellings into `DictEntry::code`.
- `customCode` is Rime's user code, stored in `DictEntry::custom_code`. When
  `spellings` is absent, the host also tries to encode `customCode` into
  `DictEntry::code` (for example space-separated syllables); an unknown code
  may still produce a phrase with an empty dictionary code for components that
  only need custom-code learning.
- `comment`, `preedit`, `type`, `quality`, `weight`, `commitCount`, `start` and
  `end` are optional with the defaults above. `weight` is `DictEntry::weight`
  and is independent of candidate `quality`.

```js
const phrase = dict.candidate({
    text: "你好",
    spellings: ["ni", "hao"],
    preedit: "ni hao",
    weight: entry.weight,
    type: "phrase",
    start: candidate.start,
    end: candidate.end,
});
```

`dictionary().decode(candidate)` decodes the code of a candidate view's
genuine native `Phrase` (or `Sentence`) through that dictionary and returns a
fresh `string[]` of syllables, or `null` when the candidate is not a native
phrase or its code cannot be decoded. The syllable alphabet must match the
dictionary used to decode. Modifying the returned array does not affect the
candidate.

### View lifetime

A view is valid during the call that produced it. A candidate read from a
candidate stream is valid as long as that stream is. Using one later throws
instead of reading freed state. Anything crossing a serialisation boundary, such
as a JSON round trip or hand-built object, is plain data and becomes a new
candidate without the original identity.

## Segments, composition and string indices

### The current segment

`context.segment` is the segment of the current call. Translators, filters and
segmentors all receive the same view as an argument; writing through either
handle modifies the same segment.

| Member | Access |
| --- | --- |
| `start`, `end`, `length`, `status`, `selectedIndex`, `prompt` | readable |
| `selectedCandidate` | the candidate at `selectedIndex`, an existing candidate view or `null`; prepares the menu |
| `getCandidateAt(index)` | the candidate at `index`, an existing candidate view or `null`; prepares the menu |
| `tags` | read-only array, freshly built each time |
| `hasTag(tag)`, `addTag(tag)`, `removeTag(tag)` | read and edit the live tag set |
| `setPrompt(text)` | write the segment prompt |
| `setStatus(name)` | set the segment status |

`setStatus` accepts `"void"`, `"guess"`, `"selected"` and `"confirmed"`.

`selectedCandidate` and `getCandidateAt()` return live candidate views with the
segment's lease. They work even before anyone has paged the menu and return
`null` when the segment has no menu, the index is past the last candidate, or
the segment is void. Use them to read the choice each earlier segment made;
`context.getSelectedCandidate()` still reads only the back segment.

Writes go to what Rime is holding and take effect for the rest of the round.
The view is a lease: valid during the call, and later use throws.

Outside a component call, `context.segment` returns the last segment of the
composition, or `null` when there is none.

### The composition view

`context.composition` is a read-only view of the live segmentation:

| Member | Meaning |
| --- | --- |
| `segments` | array of live segment views |
| `back` | the last segment view, or `null` |
| `empty` | boolean |
| `currentStart`, `currentEnd` | JavaScript string indices of the current range |
| `syllables` | array of `{ start, end }`, the union of selected candidate boundaries and segment bounds |
| `hasFinishedComposition()` | boolean, Rime's rule for a finished composition |

`back` and `empty` are properties; `hasFinishedComposition()` is a method. The
composition object is read-only, but its segment views remain writable as
described above. The views are valid for the call that produced the
composition view.

`syllables` is a flat array copy. A segment with a selected Rime phrase
contributes that phrase's boundaries; every segment contributes its own bounds.
It matches what librime-lua's `Composition:spans()` builds and can be used to
cut a partial commit at the Nth syllable. Scripts never hold Rime's `Spans` or
`Phrase`.

### Indices

`start`, `end`, `length`, `context.caretPos` and `context.confirmedPos` are
indices into the JavaScript string `context.input`, matching `.length`,
`.slice()` and `.indexOf()`. Rime stores UTF-8 byte offsets internally; the
host converts at the boundary. Candidate ranges, `getPreedit()`, segmentor
segments and syllable boundaries use the same rule. Candidate range overrides
and learnable candidate ranges must fall on character boundaries; an index
inside a surrogate pair throws.

## Config, schema and engine

### `Schema`

| Member | Type |
| --- | --- |
| `schemaId`, `schemaName` | string |
| `selectKeys` | string, writable; sets Rime's selection keys |
| `pageSize`, `pageDownCycle` | number |
| `config` | `Config` |

On `engine.schema`, `selectKeys` is live while the other fields are a
snapshot. `schema(id)` returns an independent snapshot without touching the
engine:

```js
const defaults = schema(".default");
const firstSchema = defaults?.config.getString("schema_list/@0/schema");
```

A dot-prefixed id reads a deployed top-level config, so `".default"` reads
`default.yaml`. The schema id is reported verbatim; `schemaName` falls back to
the id when `schema/name` is absent, and `pageSize` falls back to `5` when
`menu/page_size` is missing or not positive. `null` means the deployed config
is missing or unreadable. The config is deep-copied and does not track later
deployments, option changes or `applySchema()`; changing the snapshot changes
only that snapshot.

### `Config`

Paths are slash-separated, such as `"menu/page_size"`.

| Method | Result |
| --- | --- |
| `get(path)` | boolean, number, string, array, object, `null`, or `undefined` for an absent path |
| `set(path, value)` | boolean; writes a boolean, number, string, array, object or `null` |
| `getBool(path)`, `getInt(path)`, `getDouble(path)`, `getString(path)` | value or `undefined` |
| `getListSize(path)` | number |
| `isNull(path)`, `isValue(path)`, `isList(path)`, `isMap(path)` | boolean |
| `setBool(path, v)`, `setInt(path, v)`, `setDouble(path, v)`, `setString(path, v)` | boolean |

Scalars are converted on read: `true` and `false` become booleans, a number
stays a number, and anything else is a string. `"0012"` keeps its leading
zeroes and stays a string. An empty value reads as `null`; lists and maps become
arrays and objects recursively.

A key name or sequence stored as a bare number therefore arrives as a number.
Use `getString` when the exact text matters.

List entries use Rime's `@0`, `@1`, … spelling. Typed getters accept only that
form; `get()` also accepts a bare integer:

```js
config.getString("key_binder/bindings/@0/accept");  // canonical form
config.get("key_binder/bindings/0/accept");         // the same entry
```

A list of maps reads in one call:

```js
const bindings = config.get("key_binder/bindings");   // an array of maps
const accept = config.getString("key_binder/bindings/@0/accept");
```

Writes change the loaded config in memory. Writing it back to disk is not
exposed on schema or engine configs: deployment and reload belong to Rime, and
a component has no way to request them. Use a `configFile()` handle when a
component owns a YAML file and needs explicit saves.

### `ConfigFile`

`configFile(file)` opens a YAML config file as a `ConfigFile`, which inherits
all `Config` methods and adds:

| Method | Result |
| --- | --- |
| `save()` | boolean; writes the current values back to the file |

A relative path is resolved under `<userDataDir>/`; an absolute path is used as
given. The shared data directory is not searched. A missing file starts as an
empty config, while an existing malformed YAML file throws. `save()` writes
through a temporary file in the same directory and replaces the target,
returning `false` on an I/O failure such as a missing parent directory. The
handle keeps its in-memory values; open the file again to see changes written
by another handle or process. Use `getInstallationId()` for read-only
`installation.yaml` lookups.

```js
const preferences = configFile("preferences.yaml");
const previous = preferences.getBool("show_preview") ?? true;
preferences.setBool("show_preview", !previous);
preferences.save();
```

### `Engine`

| Member | Result |
| --- | --- |
| `context`, `schema`, `shared` | the engine's context, schema and shared object |
| `applySchema(id)` | switches to another schema |
| `commitText(text)` | commits text directly |
| `processKey(repr)` | boolean; feeds a key back into the engine |
| `processor(name, { namespace })` | native `Processor` named as in `engine/processors`, bound to this schema and namespace |
| `translator(name, { namespace })` | native `Translator` named as in `engine/translators`, bound to this schema and namespace |

A key fed through `processKey()` goes through the processor chain again,
including the current processor. Ignore your own injected keys:

```js
let sending = false;
process(key) {
    if (sending) return "noop";
    sending = true;
    try { engine.processKey("Down"); } finally { sending = false; }
    return "accepted";
}
```

### Native `Processor`

`engine.processor(name)` looks up `name` in Rime's component registry and
creates a processor bound to the current schema and optional `namespace`
(default `""`). It works for Rime's built-in processors such as `selector`,
`ascii_composer` or `speller`, and for any Processor registered by another
loaded Rime module, including an external native plugin. The component does not
have to appear in `engine/processors`. The returned handle is not registered in
the engine's processor chain; hold it and call `process(key)`:

| Method | Result |
| --- | --- |
| `process(key)` | `"accepted"`, `"rejected"` or `"noop"` |

`key` can be a `KeyInfo` or its `repr` string such as `"Control+j"`. The call is
synchronous and may select, commit or edit the input; its effects are visible
immediately. The native component reads the same config paths and options as it
would in the chain:

```js
const selector = engine.processor("selector");
schema.selectKeys = "12345";
const result = selector.process(parseKey("2"));  // "accepted"
```

Use this for small rules around Rime's own key handling; do not wrap a
processor to rebuild what `Context` already exposes.

The plugin only resolves components that are already registered with Rime. It
does not load native modules or ship them; availability, loading and ABI
compatibility of external modules are Rime and platform responsibilities (see
[Windows ABI](windows-abi.md)).

### Native `Translator`

`engine.translator(name)` looks up `name` in Rime's component registry and
creates a translator bound to the current schema and optional `namespace`
(default `""`). It works for Rime's built-in translators such as
`script_translator` or `table_translator`, and for any Translator registered by
another loaded Rime module. The component does not have to appear in
`engine/translators`. It reads `<namespace>/dictionary`, prism, packs, user
dictionary and options as it would in the chain.

| Method | Result |
| --- | --- |
| `query(input, segment?, limit?)` | `Candidate[]`, at most `limit` (default `1000`) |
| `iterate(input, segment?, limit?)` | lazy `IterableIterator<Candidate>`, at most `limit` (default: until exhausted) |

Pass the live segment when the translator uses its start, end or tags:

```js
const custom = engine.translator("script_translator",
                                 { namespace: "custom_phrase" });
for (const candidate of custom.iterate(input, segment)) {
    yield candidate;
}
```

Candidate ranges always use `context.input` indices, even when `input` queries
only part of the composition. Candidate views from `query()` and `iterate()`
also expose `queryRange`, the half-open span in the query input that produced
them, preserved by `with()` and `genuine`; see [Candidate views](#candidate-views).

`query()` is a snapshot: all candidates are materialised before it returns, and
the views remain valid after the call. A later query does not disturb them. Use
it for small menus or when every candidate is needed anyway.

`iterate()` starts the native query when called, but pulls one candidate per
`next()`. Breaking out of `for...of`, or calling `iterator.return()`, releases
the native translation immediately; `next()` after that returns
`{ done: true }`. With no `limit` it runs until the translation is exhausted,
so it does not inherit `query()`'s 1,000-candidate default. A positive `limit`
stops after that many candidates; zero or a negative limit yields none. The
iterator is single-pass and `[Symbol.iterator]()` returns itself. Candidate
views from it remain valid after it closes, like `query()` results. An
unfinished iterator is tied to the component that created the translator
handle: after that component is destroyed, `next()` throws instead of touching
a dead native translator, while `return()` still closes it.

## Reading and changing the composition

### `Context` properties

Properties are read on each access:

| Property | Type and meaning |
| --- | --- |
| `input` | string, the whole composition input |
| `caretPos` | number |
| `confirmedPos` | number, where the accepted prefix ends |
| `segments` | array of segment views |
| `segment` | the current or last segment view, or `null` |
| `composition` | read-only view of the whole composition |
| `commitHistory` | array of `{ type, text }`, oldest first, at most 20 |
| `options`, `properties` | read-only objects, copied |

Read methods:

| Method | Result |
| --- | --- |
| `getCommitText()`, `getScriptText()` | string |
| `getPreedit()` | `{ text, caretPos, selStart, selEnd }` |
| `getCandidatePreview()` | `{ textBeforeSelection, selectedText, textAfterSelection }` |
| `getSelectedCandidate()` | a plain candidate object, or `null` |
| `isComposing()`, `hasMenu()` | boolean |
| `getOption(name)` | boolean |
| `getProperty(name)` | string |

Read the current segment's candidates through
`context.segment.getCandidateAt(index)`, and check for a finished composition
through `context.composition.hasFinishedComposition()`.

`confirmedPos` is where editable input begins: the end of the last segment
whose status is `selected` or `confirmed`, or `0` when none exists. Looping over
`segments` gives the same value:

```js
let confirmed = 0;
for (const segment of context.segments) {
    if (segment.status !== "guess" && segment.status !== "void") {
        confirmed = segment.end;
    }
}
// confirmed === context.confirmedPos
```

A processor can put a `confirmed` segment back to `selected` before Rime's own
editor decides the composition is finished. That is how a schema keeps a
just-built sentence editable; see `sample/js/confirmed_prefix.js`.

`reopenPreviousSegment()` is different: it reopens the trailing zero-length
segment Rime keeps for pending input.

### Ordinary composition actions

These can be called from any component entry point:

| Method | Result | Notes |
| --- | --- | --- |
| `commit()` | boolean | |
| `pushInput(text)`, `popInput(count = 1)`, `deleteInput(count = 1)` | boolean | |
| `clear()` | nothing | |
| `select(index)`, `highlight(index)` | boolean | |
| `deleteCandidate(index)` | boolean | false when there is no candidate at that index; otherwise only updates selection and fires the delete signal |
| `confirmCurrentSelection()`, `deleteCurrentSelection()` | boolean | the delete form returns false when the selection has no candidate |
| `beginEditing()` | nothing | |
| `clearTransientOptions()` | nothing | |
| `setOption(name, on)`, `setProperty(name, value)` | nothing | may recompose |

Some of these re-run filters and may start a new round, so they are kept apart
from plain reads.

`select(index)` selects the back segment's candidate and fires `select`.
`highlight(index)` only moves the current selection: it clamps to the available
candidates, returns `false` when the index is unchanged or there is no menu,
and fires `update` (not `select`) without changing the segment status. Use
`highlight()` after `refreshNonConfirmedComposition()` when a filter reorders
candidates.

### Processor or after option/property callback only

| Method | Result | Notes |
| --- | --- | --- |
| `refreshNonConfirmedComposition()` | boolean | recomposes synchronously |
| `clearNonConfirmedComposition()` | boolean | drops unconfirmed segments |

Calling one from a translator, filter, segmentor or a `{ order: "before" }`
option/property callback throws:

```text
"<name> is only available to a processor or an after option/property callback"
```

A filter must not recompose the round it is filtering. An after option or
property callback may refresh once so the menu follows a new option, for example
a filter that switches character sets with an option. A `before` callback runs before Rime updates the
component conditions, and an `update` callback runs inside `Compose`; neither
is an allowed boundary.

### Processor or after-select callback only

| Method | Result |
| --- | --- |
| `setInput(text)` | nothing |

Calling it elsewhere throws:

```text
"setInput is only available to a processor or an after-select callback"
```

A `select` callback runs after Rime's own selection handling by default; see
[Event subscriptions](#event-subscriptions). Rewriting the input there starts a
new composition synchronously and emits `update`, so it is allowed after Rime
has finished with the selection, not in `{ order: "before" }` or in an `update`
callback it triggers. Removing an auxiliary code from the input after choosing a
candidate relies on this boundary.

### Processor only

| Method | Result |
| --- | --- |
| `setCaretPos(pos)` | nothing |
| `clearPreviousSegment()` | nothing |
| `reopenPreviousSegment()` | nothing |
| `reopenPreviousSelection()` | nothing |
| `abortComposition()` | nothing |

Calling one from another entry point throws:

```text
"<name> is only available to a processor"
```

These actions are restricted to processors.

### Commit callback only

| Method | Result |
| --- | --- |
| `showOnEmpty(tags?)` | nothing |

`showOnEmpty(tags?)` requests a zero-length placeholder segment for the
composition update that follows a commit. `tags` is optional; when present it
must be an array of non-empty strings. The host always adds the reserved
`placeholder` tag, waits for the update caused by the commit, and inserts the
segment before Rime recomposes, but only if the next update still has empty
input. If input arrives first, the request is dropped. Multiple calls during
one commit merge their tags.

This is not a Rime API: without a segment, Rime skips segmentors and trims
empty segments, so a translator cannot produce candidates on empty input.
Request it from a `commit` callback when a translator will answer for one of
the tags:

```js
context.on("commit", () => {
    context.showOnEmpty(["prediction"]);
});

// in a translator:
if (input === "" && segment.hasTag("prediction")) {
    yield { text: "next" };
}
```

Use your own tag to scope translators, filters and processors; the reserved
`placeholder` tag identifies the segment. Normal input replaces the placeholder
through the segmentor path, and `clear()` / `abortComposition()` remove it.
Request it only when a translator will yield candidates for one of the tags;
otherwise the placeholder leaves an empty composition. Calling it outside a
`commit` callback throws
`"showOnEmpty is only available in a commit callback"`; invalid `tags` throw
`TypeError`.

## Event subscriptions

Subscribe with `context.on(name, callback, options?)`:

```js
const subscription = context.on("commit", () => { /* ... */ });
const beforeSelect =
    context.on("select", () => { /* ... */ }, { order: "before" });
subscription.off();
```

| Event | Callback argument |
| --- | --- |
| `commit`, `update`, `select`, `delete`, `abort` | none |
| `optionUpdate`, `propertyUpdate` | the option or property name |
| `unhandledKey` | `KeyInfo` |

`options` is optional:

| Option | Type | Meaning |
| --- | --- | --- |
| `order` | `"before"` or `"after"` | When to run relative to Rime's own handler; default `"after"` |

- `"after"` (the default) runs after Rime's handler for the event, preserving
  the behavior of subscriptions without options. `"before"` runs before it.
- Within one phase callbacks run in subscription order. All `before` callbacks
  run before Rime's own handler and all `after` callbacks after it, regardless
  of registration order.
- In a `select` callback with `{ order: "before" }`, the segment still has status
  `selected` and Rime has not yet closed, confirmed or advanced the
  composition. The `"after"` phase sees Rime's updated composition and may call
  `setInput()` (see the permission section above).
- `"after"` is relative to Rime's own handler on `context`, not a guarantee that
  every built-in component has already run. Components subscribe on the same
  signal in creation order; a processor created before a native `Memory`
  translator can receive `commit` or `delete` before that translator updates
  the user dictionary.
- A `before` callback for `optionUpdate` or `propertyUpdate` runs before Rime
  updates the component conditions for the new option or property; it cannot
  call `refreshNonConfirmedComposition()` or `clearNonConfirmedComposition()`.
- An unknown event name throws; non-object `options` or an `order` other than
  `"before"` or `"after"` throws `TypeError`.

`ContextEventMap`, `ContextEvent` and `ContextEventOptions` are type-only
exports describing callback signatures, the event-name union, and the options
object. At runtime an event is a string:

```ts
import type {
  Context,
  ContextEvent,
  ContextEventMap,
  ContextEventOptions,
} from "rime";

function once<E extends ContextEvent>(
  context: Context,
  event: E,
  callback: ContextEventMap[E],
  options?: ContextEventOptions,
) {
  const subscription = context.on(event, callback, options);
  // release it later
  return subscription;
}
```

- A subscription is dropped when the component is destroyed, whether or not
  `off()` was called.
- It may be created in `create()` or any handler, including while a candidate
  stream is being read.
- A throwing callback is logged and swallowed; it must not unwind through
  Rime's C++ stack.
- The `update` callback runs during `Compose`, so treat it as re-entrant.
- There is no `Connection`, and no subscription outside a component.

## The `rime` module

```js
import { Context, Config, Schema, Engine } from "rime";
```

The constructors exist for `instanceof`; scripts cannot create instances because
the host owns every one. The module also exports `Candidate`, `Segment`,
`Composition`, `Subscription`, `Reverse`, `Store`, `ComponentData`,
`Processor`, `Translator`, `Dictionary`, `UserDictionary`, `Projection`,
`Opencc` and `ConfigFile` the same way.

Other exports:

| Export | Type | Meaning |
| --- | --- | --- |
| `apiVersion` | number | the contract revision described here; currently `2` |
| `version` | string | librime's version |
| `userDataDir`, `sharedDataDir` | string | the directories Rime is using |
| `userId`, `syncDir` | string | the user id and sync directory; startup snapshots from rime's deployer |
| `getInstallationId()` | `string` or `null` | reads `installation_id` from `<userDataDir>/installation.yaml` on every call |
| `distribution` | `{ name, codeName, version }` | the running distribution |
| `KeyModifier` | modifier bit object | bits for `KeyInfo.modifier` |
| `parseKey(text)` | `KeyInfo` or `null` | parses a key name the way Rime does |
| `parseSequence(text)` | `KeyInfo[]` or `null` | parses a key sequence the way Rime does |
| `reverse(name)` | `Reverse` | opens a reverse lookup dictionary |
| `reverseFile(file)` | `Reverse` | opens a reverse lookup dictionary from a data file |
| `store(name)` | `Store` | opens a small persistent store for component state |
| `componentData(engine, { name, scope })` | `ComponentData` | opens a component's private data directory |
| `dictionary(name)` / `dictionary(engine, { namespace })` | `Dictionary` | opens a compiled static dictionary |
| `userDictionary(name)` / `userDictionary(engine, { namespace })` | `UserDictionary` | opens the user dictionary for learning and lookup |
| `projection(rules)` | `Projection` | compiles spelling-algebra rules |
| `opencc(config)` | `Opencc` | opens an OpenCC text converter |
| `schema(id)` | `Schema` or `null` | reads a deployed schema config as an independent snapshot; dot-prefixed ids read top-level configs |
| `configFile(file)` | `ConfigFile` | opens a YAML config file; relative paths resolve under `<userDataDir>/` and `save()` writes it back explicitly |

For wall-clock milliseconds use `Date.now()`; `rime` no longer wraps it.

`getInstallationId()` reads `<userDataDir>/installation.yaml` afresh on every
call with Rime's config parser and returns its `installation_id`. It returns
`null` when the file is missing, cannot be parsed, or has no non-empty value;
it never returns `"unknown"` or generates an ID. Do not treat the result as a
stable hardware identifier: users may rename the installation or copy the file
between devices, and a deployment or edit is visible on the next call. `userId`
is different: it is the deployer's startup snapshot and can remain `"unknown"`
until an `installation_update` task runs in the process. Call
`getInstallationId()` when a component needs the current installation, such as
when choosing a statistics shard; read it once per component setup rather than
in a hot loop, and retry later if it is `null` before deployment has created
the file. Use `configFile()` when a component needs to read or explicitly save
another YAML file.

### `KeyInfo` and modifiers

`KeyInfo` is a plain object built for the duration of the call:

```js
KeyInfo = {
  repr,                         // e.g. "F4", "Shift+space"
  keycode, modifier,            // raw values from Rime; modifier is a bitmask
  shift, ctrl, alt, caps, super, release,   // booleans
}
```

`KeyModifier` names the bits:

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

`parseKey` compares an incoming key with one written in a schema, such as a
`key_binder` `accept`. Rime owns key names, so `parseKey("`")` and
`parseKey("grave")` give the same key. Compare `keycode` and `modifier` for an
exact match:

```js
const wanted = parseKey(binding.accept);   // "Control+j", "space", "`", ...
if (wanted && key.keycode === wanted.keycode &&
    key.modifier === wanted.modifier) { /* ... */ }
```

For a flag test, mask the bit:

```js
if ((key.modifier & KeyModifier.Control) !== 0) { /* Ctrl is held */ }
```

`repr` is Rime's canonical spelling, not always what the schema wrote: the
backtick comes back as `grave`. Compare the numbers, not the text.

`parseSequence` reads the syntax a schema writes in `send_sequence`:

```js
const keys = parseSequence("{Up}a{Control+j}");   // three KeyInfo objects
for (const one of keys) engine.processKey(one.repr);
```

## Dictionaries, learning and component storage

### `Reverse`

`reverse(name)` opens a reverse lookup dictionary from the schema's data
directory. It is a live handle, not a snapshot:

| Method | Result |
| --- | --- |
| `lookup(text)` | the code Rime stored for `text`, or `null` |
| `lookupStems(text)` | the stems Rime stored for `text`, or `null` |

`reverseFile(file)` opens a reverse lookup dictionary shipped as a data file,
such as `lua/lunar.db` or `lua/data/charset.reverse.bin`. A relative name is looked up in the user data
directory first and the shared one second; an absolute path is used as given.
Both factories throw when the file cannot be loaded.

### `Dictionary`

`dictionary(name)` opens `<name>.table.bin` and `<name>.prism.bin` from the
schema data directory. It is read-only and assumes the prism is named after the
dictionary.

`dictionary(engine, { namespace })` opens what the schema selects under that
namespace:

- `<namespace>/dictionary`
- `<namespace>/prism` (default: the dictionary)
- `<namespace>/packs`

`namespace` defaults to `"translator"`, so `dictionary(engine)` is the schema's
translator dictionary. Use the namespace form when the schema gives the prism
another name or loads packs.

| Method | Result |
| --- | --- |
| `lookup(code, { predictive, limit })` | `{ text, comment, preedit, weight, spellings, commitCount }[]` |
| `decode(candidate)` | fresh `string[]` of the genuine phrase's syllables, or `null` |
| `candidate(spec)` | opaque native phrase candidate output |

`lookup()` returns copies. `spellings` decodes the entry's dictionary code into
canonical syllables and is a fresh array; `commitCount` is the stored commit
count (`0` for static entries). `weight` is the dictionary entry weight, not
candidate quality. Score internals such as `remainingCodeLength` are not
exposed.

```js
export function create({ engine }) {
    const dict = dictionary(engine, { namespace: "translator" });
    for (const entry of dict.lookup("ni hao", { predictive: true, limit: 20 })) {
        // entry: { text, comment, preedit, weight, spellings, commitCount }
        console.log(entry.spellings);
    }
    return {
        *translate(input, segment) {
            const first = dict.lookup(input)[0];
            if (first) {
                yield dict.candidate({
                    text: first.text,
                    spellings: first.spellings,
                    comment: first.comment,
                    quality: first.weight,
                    start: segment.start,
                    end: segment.end,
                });
            }
        },
    };
}
```

### `UserDictionary`

`userDictionary(name)` opens the user dictionary for `name`. A dictionary with
a variant suffix such as `luna_pinyin.simp` uses the language component before
the dot, as Rime does for `translator/dictionary`.

`userDictionary(engine, { namespace })` reads the schema settings under that
namespace:

- `enable_user_dict` (default `true`)
- `user_dict` (default: the language component of `dictionary`)
- `db_class` (default `userdb`)
- `namespace` (default `"translator"`)

It throws when the schema disables the user dictionary, so a component that
treats learning as optional should catch that.

The handle is bound to the component that opened it: open it in `create()` and
use it from handlers. `learn()` and `forget()` write straight to the user
database and do not participate in the current composition's native learning
transaction. Another handle for the same dictionary sees the write, as does
the next process. To have Rime learn a candidate a component produces itself,
build it with `candidate()` and yield it; see
[Learnable candidates](#learnable-candidates).

| Method | Result |
| --- | --- |
| `lookup(code, { predictive, limit })` | `{ text, comment, preedit, customCode, weight, spellings, commitCount }[]` |
| `learn(entry, commits = 1)` | boolean; `entry` is `{ text, customCode }` |
| `forget(entry)` | boolean; removes one commit from `entry` |
| `candidate(spec)` | opaque candidate output that Rime's native memory learns |
| `reload()` | boolean; rebuilds the in-memory cache after an external sync |

`customCode` is required and is the code Rime should store, usually with
syllables separated by spaces. The host does not infer it from the text.
`lookup()` also returns `spellings` (the whitespace tokens of `customCode`) and
`commitCount`.

`candidate(spec)` takes `text` and a non-empty `customCode`, plus optional
`comment`, `preedit`, `type`, `quality`, `weight`, `commitCount`, `start` and
`end`; invalid fields throw. It performs no write by itself: yield the opaque, frozen result from a
translator or filter so Rime's native memory learns or deletes it on commit or
candidate deletion.

`learn()` and `forget()` return `false` when the user database refuses the
update, for example when read-only. Opening a handle throws when the dictionary
cannot be loaded. The name form uses the default `userdb` class; the namespace
form follows `db_class`.

### `Projection`

`projection(rules)` compiles spelling-algebra rules as a schema would put them
in a `spelling_algebra` list. `apply(text)` returns the transformed text, or
`null` when no rule applies.

```js
const p = projection(["xlit/ABCD/abcd/"]);
p.apply("ABC");   // "abc"
p.apply("123");   // null
```

### `Opencc`

`opencc(config)` opens an OpenCC 1.0 JSON config, using the same lookup order as
Rime's simplifier: a relative name is looked up in `<userDataDir>/opencc/`
first and `<sharedDataDir>/opencc/` second; an absolute path is used as given.
Old `.ini` configs and missing files throw. A config that exists but fails to
load is logged by librime and behaves as a no-op converter: text is returned
unchanged and word conversion has no forms.

The handle is bound to the component that opened it; open it in `create()` and
reuse it.

| Method | Result |
| --- | --- |
| `convertText(text)` | converted text, or `text` when there is no conversion |
| `convertWord(text)` | dictionary forms for the whole word, or `null` when no entry matches |
| `randomConvertText(text)` | a random variant, or `text` when there is no conversion |

```js
const converter = opencc("t2s.json");
converter.convertText("電話號碼");   // "电话号码"
converter.convertWord("裡");         // ["里"]
```

### `Store`

`store(name)` opens a small persistent JSON key/value store under the user data
directory for component state, not Rime learning.

Values must be representable by `JSON.stringify`; functions and cycles throw on
`set()`. `get()` and `entries()` return fresh copies, so changing one does not
write the store.

Writes are immediate and visible to the next process. Use `dictionary()` or
`reverse()` for static schema data and `userDictionary()` for learned words.

A store keeps every value in memory and rewrites one JSON file on every change,
so it is not for dictionary-sized tables. One store per name is shared by every
handle in the process; a processor and its filter can share the same records
this way.

The handle is bound to the component that opened it: open it in `create()` and
reuse that handle. A handle opened inside a callback is leased to that call.
`name` is a plain file name, not a path.

| Method | Result |
| --- | --- |
| `get(key)` | the parsed value, or `undefined` |
| `set(key, value)` | writes a JSON value |
| `delete(key)` | boolean, true when the key existed |
| `keys()` | the keys without their values |
| `entries()` | a plain prototype-less object of parsed values |
| `clear()` | removes every entry |

### `ComponentData`

`componentData(engine, { name, scope })` opens a private directory for a
component's own files. It is not Rime's user dictionary, is never stored in a
`.userdb` database, and is not included in Rime's user-dictionary sync. Use it
for data that is too large or too file-shaped for `store()`, such as a compact
table, a counter shard, or a fixed-word export file. Learned words still belong
in `userDictionary()`, and static schema data still belongs in schema
dictionaries or reverse files. See
[Files, static data and caches](files.md) for storage choices, atomic
replacement with `std`/`os`, binary caches and text-preserving YAML edits.

`scope` defaults to `"schema"` and selects one of two locations:

| Scope | Directory |
| --- | --- |
| `"schema"` | `<userDataDir>/js-data/schema/<schemaId>/<name>/` |
| `"user"` | `<userDataDir>/js-data/user/<name>/` |

`name` is a plain directory name, not a path; choose a name unique to the
component or subsystem using it, such as `example.fixed` or `example.stats`. The
handle is bound to the component that opened it: open it in `create()` and
reuse that handle. A handle opened inside a callback is leased to that call.

All file names are relative paths inside the directory. Absolute paths, `..`,
backslashes, NUL, drive/colon separators and the reserved `.tmp` directory are
rejected. Parent directories are created by writes. Paths use `/` in the API;
`list()` returns `/`-separated relative paths in sorted order, optionally
filtered by a relative path prefix (`"dir/"` lists that directory's files).

| Method | Result |
| --- | --- |
| `list(prefix?)` | sorted relative paths of regular files, optionally filtered by prefix |
| `exists(name)` | boolean, true for a regular file |
| `readText(name)` | UTF-8 text, or `null` when the file is absent; invalid UTF-8 throws |
| `writeText(name, text)` | writes UTF-8 text through an atomic replacement |
| `readBytes(name)` | a fresh `Uint8Array` copy, or `null` when absent |
| `writeBytes(name, bytes)` | writes a `Uint8Array` or `ArrayBuffer` through an atomic replacement |
| `remove(name)` | boolean, true when the file existed |

Reads return `null` for a missing file and throw for a directory or other
non-file entry. Writes are atomic: a temporary file under the private `.tmp`
directory is renamed over the target, so a failed write leaves the previous
file intact. `list()` hides `.tmp`. There are no cross-file transactions or
file locks; components that write concurrently should coordinate through their
own component state or write separate files. A failed or interrupted write
does not corrupt an existing file, but it may leave an unreferenced file under
`.tmp`.

## Logging

`console` writes to Rime's log, not stdout, so it behaves the same under a
daemon and in a terminal.

| Method | Log level |
| --- | --- |
| `console.debug`, `console.info`, `console.log` | INFO |
| `console.warn` | WARNING |
| `console.error` | ERROR |

Arguments are joined with spaces. Strings are shown as they are; other values
use JSON, so `{ a: 1 }` reads as `{"a":1}`.

- A value JSON cannot represent, such as a cycle or a throwing `toJSON`, falls
  back to the value's own string form, which for a plain object is
  `[object Object]`.
- A value with no string form, such as a `Symbol`, prints as
  `<unprintable value>`.
- An `Error` prints its message followed by its stack.
- Each line carries the component name:

```text
js: 'date_translator': unexpected input "2000-13-01"
```

Console methods are synchronous, write one log record per call and return
`undefined`. An unformattable value cannot break a component. Do not call them
from a loop over candidates.

`std.printf` is available after `import * as std from "std"`, but it writes to
stdout, which a daemon usually discards. Use `console`.

## Error fallbacks

A throwing handler does not break the engine. The host logs the message and
script stack, then applies the neutral behaviour:

| Component or handler | Fallback |
| --- | --- |
| translator, before the first candidate | no candidates; the next translator gets its turn |
| translator, after yielding | keeps candidates already served and stops |
| filter | upstream translation passes through, including what was read |
| processor | `"noop"` |
| segmentor | continue with the segmentation unchanged |
| `tagsMatch` | `false`, so the filter does not apply |

A candidate that is neither a string nor an object, or that has no `text`,
stops that translation for the rest of the round; candidates already yielded
are kept. Spreading a candidate view hits exactly that case, and the message
says so.

## State, lifetime and cleanup

There is one JavaScript runtime per process, shared by every engine and session.

- Module top-level state is process-wide, shared by schemas and sessions.
- Per-component state belongs in the `create()` closure.
- State shared by components of one engine belongs in `engine.shared`, which is
  dropped with the engine's last component.
- Components live as long as the engine that created them and are destroyed on
  reload or shutdown.

`engine`, `engine.context`, `engine.schema`, `engine.schema.config`,
dictionary handles and component data handles are leased. They work while the
component is alive; using one after destruction throws:

```text
"<name> is no longer live; it belonged to a component that has been destroyed"
```

Candidate and segment views are narrower: valid only for the call that produced
them.

JavaScript calls are serialised by the host, and the engine's stack limit is
refreshed on every entry. A script may call back into the engine, for example
`context.commit()`, without corrupting state.

### `dispose()`

Called once when the component is destroyed: on engine reload, schema change or
plugin shutdown. It must be idempotent and must not throw. A throw is logged and
swallowed so teardown completes. Nothing in the host calls into the component
afterwards.

Either name is accepted:

```js
export function create() {
  return {
    translate() { /* ... */ },
    dispose() { /* ... */ },
    [Symbol.dispose]() { /* ... */ },
  };
}
```

If both are defined, `dispose()` runs once. The host calls only this sync
teardown method; use `using` or `try`/`finally` to release resources earlier.

`[Symbol.asyncDispose]` is not used, and neither is an async teardown. The host
never awaits, so only the part before the first `await` would run.

## Optional resource limits

Two environment variables bound script damage. Both are off by default:

| Variable | Effect |
| --- | --- |
| `RIME_JS_TIMEOUT_MS` | aborts a call into JavaScript after this many milliseconds |
| `RIME_JS_MEMORY_MB` | caps the runtime heap |

Both are read once when the runtime is created and must be whole positive
integers. Anything else, including a negative value or a unit suffix, is logged
at WARNING and ignored, leaving that limit off.
