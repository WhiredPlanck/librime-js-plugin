---
name: librime-js
description: Write, review, or port a JavaScript component for the librime-js RIME plugin. Use when a schema needs a js_translator, js_filter, js_processor, or js_segmentor, or when porting a librime-lua component.
---

# Writing a librime-js component

The full contract is `doc/js-api.md`; `AGENTS.md` covers the repository
workflow. This page is the working checklist, and the files in `sample/js/`
are complete, tested examples of the same rules. Paths here are relative to
the librime-js repository root, not to this skill directory.

## 1. Choose the component type

| Schema class | Handler | Use it to |
| --- | --- | --- |
| `js_translator` | `translate(input, segment)` | produce candidates |
| `js_filter` | `filter(translation)`, optional `tagsMatch(segment)` | rewrite or reorder candidates |
| `js_processor` | `process(key)` | handle a key or edit the composition |
| `js_segmentor` | `segment(segmentation)` | mark a part of the input with tags |

## 2. Put the file where the specifier points

A schema names a component as `<class>@<specifier>`:

```yaml
patch:
  engine/translators:
    - js_translator@date_translator
```

- A bare name resolves under `<user data>/js/` and then `<shared data>/js/`,
  trying `<name>`, `<name>.js` and `<name>/index.js`. If no file matches, it is
  an export of `rime.js`.
- `./date.js` and `sub/date` name a file directly.
- A leading `*` from a Lua config is accepted and ignored.

The **identity** is the name after removing `*`, `./`, `.js` and `/index`; a
path outside the search root keeps only its file name. It is `name` in
`create({ name })`, the prefix of the component's config keys, and the default
candidate `type`.

## 3. Export handlers

Prefer a factory when the component has state:

```js
export function create({ engine, name }) {
    const { context, schema } = engine;
    const limit = schema.config.getInt(`${name}/limit`) ?? 10;

    return {
        *translate(input, segment) {
            if (input !== "date") return;
            yield { text: "2026-01-01", comment: "date" };
        },
        dispose() {
            // optional; must be idempotent and must not throw
        },
    };
}
```

A stateless component may export the handler directly. Missing handlers are not
errors: a missing `translate` means no candidates, a missing `filter` passes the
upstream through, a missing `process` means `"noop"`.

Do not use `async` handlers or return a `Promise`: the host never awaits.

## 4. Produce candidates

A candidate a component creates is a string or a plain object:

```js
yield "拼";
yield {
    text: "拼",
    comment: "pīn",         // optional
    preedit: "pin",         // optional
    quality: 100000,        // optional, higher sorts first
    type: "completion",     // optional, defaults to the identity
    // start and end are optional and default to the segment range
};
```

A candidate that comes from rime is a **view**, not a copy:

```js
const { text, comment } = candidate;       // reads fine
yield candidate.with({ comment: "old" });  // same identity, one field changed
```

- `with()` accepts `text`, `comment`, `type`, `preedit`, `quality`, `start` and
  `end`.
- `start` and `end` override the view's range in `context.input`; they must be
  valid character-boundary indices. The override keeps the original candidate
  identity, and learning still uses `genuine` with its original range. Keep it
  within the current segment when the candidate should be selected.
- `{ ...candidate }` is `{}` and fails when yielded. Use `with()`.
- `type` is the current kind that rime acts on. `source` is the kind the
  candidate was produced with; a copy has no `source`.
- `kind` is the concrete native class (`"sentence"`, `"phrase"`, `"simple"`,
  `"shadow"`, `"uniquified"`, `"other"`); `with()` produces a shadow.
- `phrase` is frozen `{ language, weight, commitCount }` on a genuine native
  `Phrase` (including `Sentence`), or `null`; a shadow reports `null`, while
  `genuine.phrase` keeps it. `weight` is entry weight, not candidate `quality`.
- A view from a native `query()` or `iterate()` has `queryRange`, the
  half-open span in that query input, preserved by `with()` and `genuine`; use
  it rather than `start`/`end` when slicing a proxy query string.
- A view is valid for the call that produced it and, if it came from a
  translation, as long as that translation. Storing it is an error.

## 5. Handler shapes

Translator: the return value is an iterable, consumed lazily. `undefined` or an
empty result means "no candidates".

Filter: the argument is the upstream translation. It replays what was already
read, so lookahead and a second loop are safe. Yield upstream candidates
unchanged to keep their identity and learning.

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

Without `tagsMatch`, the schema's `<identity>/tags` list decides; with no list,
the filter applies to every segment.

Processor: return `"accepted"`, `"rejected"` or `"noop"`. `undefined` means
`"noop"`; any other value is a logged error.

```js
export function create({ engine }) {
    const { context } = engine;
    return {
        process(key) {
            if (key.repr !== "F4") return "noop";
            context.setOption("simplified", !context.getOption("simplified"));
            return "accepted";
        },
    };
}
```

Segmentor: return `undefined` for nothing, or `{ segments, stop }`. Each segment
may set `start` (defaults to the current start), `end` and `tags`.

## 6. Read config and context

Config paths are under the identity, for example `date_translator/limit`:

```js
const config = engine.schema.config;
const limit = config.getInt(`${name}/limit`) ?? 10;
const bindings = config.get(`${name}/bindings`);   // array of maps
const accept = config.getString(`${name}/bindings/@0/accept`);
```

- List entries are spelled `@0`; `get()` also accepts a bare `0`.
- A list reads as an array and a map as an object, recursively.
- Writing changes the loaded config in memory; there is no save.

Context reads: `input`, `caretPos`, `confirmedPos`, `segments`, `segment`,
`commitHistory`, `options`, `properties`, `getSelectedCandidate()`,
`getPreedit()`, `getCommitText()`. `confirmedPos` is the end of the last
selected or confirmed segment, which is where the accepted prefix ends.

Context edits: `pushInput`, `popInput`, `deleteInput`, `clear`, `select`,
`highlight`, `commit`, `setOption`, `setProperty`,
`refreshNonConfirmedComposition`, `deleteCandidate`.
`setCaretPos`, `setInput`, `abortComposition`, `reopenPreviousSegment` and the
other reopen/clear-previous methods are processor-only; calling one elsewhere
throws.

`engine.commitText(text)` commits text directly; `context.commit()` commits the
current selection.

The current segment is `context.segment` (also the `segment` argument of a
translator), and `context.segments` lists all of them. A segment has `start`,
`end`, `status`, `selectedIndex`, `prompt`, `tags`, `hasTag`, `addTag`,
`removeTag`, `setPrompt`, `setStatus` and `getCandidateAt(index)`. The
finished-composition predicate is `context.composition.hasFinishedComposition()`.

`start`, `end`, `caretPos` and the syllable spans are JavaScript string
indices into `context.input`, so `.length`, `.slice()` and `.indexOf()` line
up with them. rime's byte offsets are converted at the boundary.

To keep a confirmed segment editable, set its status back to `selected`:

```js
context.segment.setStatus("selected");
```

`reopenPreviousSegment()` is not "undo the last confirmation"; it reopens the
trailing zero-length segment for pending input.

For data, the `rime` module has narrow facades:

```js
const dict = dictionary("luna_pinyin");
const user = userDictionary("luna_pinyin");
const p = projection(["xlit/ABCD/abcd/"]);
const converter = opencc("t2s.json");
const defaults = schema(".default");
const prefs = configFile("preferences.yaml");

user.learn({ text: "你好", customCode: "ni hao" });
user.lookup("ni hao");
p.apply("ABC");   // "abc" or null
converter.convertText("電話號碼");   // "电话号码"
converter.convertWord("裡");         // ["里"] or null
```

These handles are not `Memory`/`UserDb`/`LevelDb`. `dictionary().lookup()`
entries carry `spellings` (canonical syllable tokens) and `commitCount`;
`dictionary().decode(candidate)` decodes a genuine phrase's code to a fresh
syllable array, and `dictionary().candidate({ text, spellings, customCode,
weight, commitCount, ... })` builds an opaque native phrase bound to the
dictionary language (`user_dict` when user dictionary learning is enabled).
`userDictionary()` writes the user database explicitly and does not replace
the composition's native learning transaction; use
`userDictionary().candidate(spec)` when Rime should learn a produced word.
`store(name)` holds small JSON state; for larger
component-owned files use `componentData(engine, { name, scope })`, whose
files stay outside `.userdb` and Rime user-dictionary sync. Open one handle per
component and share only cache/version state through `engine.shared`, never the
handle itself; `sample/js/sharded_pins.js` and `sample/js/input_stats.js` show
hash and date shards. Use `getInstallationId()` for the current
`installation.yaml` `installation_id`; it re-reads the file on every call and
returns `null` when unavailable, unlike the startup `userId` snapshot.
`projection()` compiles schema spelling-algebra rules; it is not a general
regex engine. `opencc(config)` opens an OpenCC 1.0 JSON config: relative names
look in `<user data>/opencc/` then `<shared data>/opencc/`, absolute paths are
used as given, and `.ini` or missing files throw. The handle offers
`convertText()`, `convertWord()` (`null` when no entry matches) and
`randomConvertText()`; open it once in `create()`. A config that exists but
fails to load logs through librime and falls back to unchanged text and no
word forms.
`schema(id)` reads a deployed schema config as an independent `Schema`
snapshot and returns `null` when unavailable; dot-prefixed ids read top-level
configs (`schema(".default")` reads `default.yaml`). `configFile(file)` opens
a YAML file as a `ConfigFile` (inheriting `Config`); relative paths resolve
under `<user data>/` only, absolute paths are used as given, missing files
start empty, and malformed YAML throws. Changes stay in memory until explicit
`save()`, which replaces the file atomically and returns `false` on I/O
failure. Reopen the file after another writer changes it, and keep
`getInstallationId()` for read-only `installation.yaml` lookups.

## 7. Compare keys the way rime does

Schema keys are not always spelled canonically: `` ` `` comes back as `grave`.
Parse both sides and compare numbers:

```js
import { parseKey, parseSequence } from "rime";

const wanted = parseKey(binding.accept);
if (wanted && key.keycode === wanted.keycode &&
    key.modifier === wanted.modifier) { /* match */ }

for (const one of parseSequence("{Up}a{Control+j}")) {
    engine.processKey(one.repr);
}
```

Keys sent with `engine.processKey()` re-enter the processor chain, including
this component. Guard with a `sending` flag so a processor does not handle its
own injected keys.

## 8. Rules that are easy to get wrong

- Module top-level state is shared by every schema and session in the process.
  Put per-component state in the `create` closure.
- A handler error is logged and the neutral result is used: no candidates, the
  upstream passes through, `"noop"`, or the segmentation is unchanged. Do not
  use `try/catch` to hide a typo.
- `type` is a kind, not an identity. Use `source` to read the kind behind a
  relabel.
- A filter sees the previous filter's output, not the dictionary's. Order
  filters in the schema accordingly.
- Do not construct native components directly, open `Memory`/`UserDb`, or
  reach librime symbols the plugin does not export; those are outside the
  contract. `engine.processor()` and `engine.translator()` only wrap components
  already registered with Rime; the plugin does not load native modules.
- Use `console.warn`/`console.error` for diagnostics; `console` writes to
  rime's log, not stdout.
- `rime.apiVersion` is the contract revision (currently 2); check it if a
  component depends on a newer one.

## 9. Porting a Lua component

1. Read the Lua and write down what it observes, decides, emits and keeps
   between rounds. Do not start from its code structure.
2. Map each need to a member in `doc/js-api.md`. A raw database, `eval`,
   config writing, dictionary entries, or async handlers are out of scope;
   `doc/porting.md` records the decisions for the known corpora.
3. Write the JavaScript against the test host first and add a case in
   `test/js/samples.test.js`; see `doc/testing.md` for the harness.
4. Add a C++ test only when the behaviour needs a real dictionary, deployment
   or key routing.
5. Compare behaviour with the original, not code shape. Note any deliberate
   difference in the component header or the porting table.

## 10. Verify

- `node --check <file>` catches syntax errors.
- `npm test` runs the host and the sample tests without building librime.
- Enable the component in a schema patch and run the plugin tests with
  `ctest --test-dir build -R rime-js`.
- On load, the log lists the handlers the component provides:
  `js: 'date_translator' provides: translate`. If the list is empty, the export
  shape is wrong.
- A source that needs no engine can be exercised by importing it in Node only
  if it does not import `rime`; otherwise use a sample test.

## 11. Where to read more

- `doc/js-api.md` — complete contract, including `Schema`, `Engine`, events and
  lifetime.
- `sample/README.md` — what each sample shows and the settings it reads.
- `doc/expression.md` — the safe JavaScript expression subset and whitelist
  interpreter used by the calculator sample.
- `doc/porting.md` — how to judge an existing Lua component before porting it.
- `doc/files.md` — files, static tables, caches and text-preserving YAML edits.
- `doc/design.md` — why an API is missing and what to do instead.
