# Contract tests for the JavaScript API

Status: design. These tests do not exist yet. They accept the v2 contract in
`doc/js-api-v2-scope.md`, and several of them are reproductions of v1 defects.

Two jobs: lock the surface, so adding a name is a deliberate act (the growth
rules in the design note depend on this); and pin the behaviour v1 gets wrong. Both are cheap, because nothing here needs a deployed
dictionary or a session, only one gear driven over a hand-built translation.

## Harness

Reuse `test/gear_fixture.h` (`GearTest`). Add two helpers to the test tree, not
to `src/`:

- `Collect(an<Translation>)` returning candidate texts in order, walking the
  translation the way `Menu` does: `Peek`, skip a null candidate, `Next`.
- `NewestInfoLog()` / `ReadFile()`, currently local to `test/gear_test.cc`,
  moved to a shared header. They use `GetLoggingDirectories()`, which upstream
  librime exports.

Drive filters directly: `filter->Apply(source, &candidates)` with an empty
`CandidateList`. No test module defines `tagsMatch` and no test schema has
`<name>/tags`, so the filter applies to every segment. No menu, no engine run.

Do not use `rime/log_sink.h`: `SetLogSink` exists only on `logging-remake`, not
upstream `master`, which is what CI builds against.

### The learning probe

`ProcessSegmentOnCommit` decides learnability with

```cpp
auto phrase = As<Phrase>(Candidate::GetGenuineCandidate(seg.GetSelectedCandidate()));
bool recognized = Language::intelligible(phrase, this);
```

The test asserts the first half directly:

```cpp
auto entry = New<DictEntry>();
entry->text = "词";
auto phrase = New<Phrase>(/*language=*/nullptr, "table", 0, 2, entry);
auto source = New<FifoTranslation>();
source->Append(phrase);
// run the JS filter over source, then:
EXPECT_TRUE(As<Phrase>(Candidate::GetGenuineCandidate(output->Peek())));
```

It is the exact predicate learning uses, so a `SimpleCandidate` fails it. It
needs no dictionary, deployment or `Memory`; `Language` stays null, because the
question is identity, not a user-dict write. It links on exported symbols only:
`FifoTranslation` and `GetGenuineCandidate` are `RIME_DLL`, `Phrase` and
`DictEntry` are header-inline. No `Menu`, no `Segment` methods, no `Registry`,
so it works merged, separate, static, and on Windows.

A "commit writes the user dictionary" test is out of scope: it needs a deployed
`.table.bin`/`.prism.bin` and turns a one-second test into a fixture problem.

## Behaviour tests

| ID | Setup | Assertion | v1 |
| --- | --- | --- | --- |
| CT-01 | translator body is `export function translate() {}` | `Query` returns null and the log has no `js: translator '<name>' failed:` | fails: logs "value is not iterable" |
| CT-02 | three candidates; filter yields the first, then throws | `Collect` gives all three, in order | fails: one |
| CT-03 | same, but the filter consumes all three, then throws | all three | fails: none |
| CT-04 | filter yields an upstream `Phrase` unchanged | result is that same `Phrase` | fails: `SimpleCandidate` |
| CT-04b | inspect an upstream view | `Object.keys` is `[]`; destructuring and `JSON.stringify` give the seven fields | n/a |
| CT-04c | filter yields `{ ...candidate }` | round ends with an error naming `with()`; nothing is fabricated | n/a |
| CT-04d | filter yields `JSON.parse(JSON.stringify(candidate))` | accepted as a new candidate with the same text, and not the original | passes |
| CT-05 | filter yields `candidate.with({ comment: "筛" })` | identity kept, `comment` overridden, `text` unchanged | fails |
| CT-06 | filter returns `undefined` without consuming | all three, unchanged | passes |
| CT-07 | filter returns a number | all three, unchanged, no exception | passes |
| CT-08 | translator yields one candidate, then throws | served, then exhausted, no second error | passes |
| CT-09 | filter yields a view kept from a previous translation | logged error, round ends, nothing fabricated | n/a |
| CT-09b | filter yields `candidate.with({ start: 9 })` | error: `start` is not overridable; `with({})` and `with({ comment })` still work | n/a |
| CT-10 | assign to a view (`c.comment = "x"`) | `TypeError` in strict mode, not a silent no-op | n/a |
| CT-11 | config with a list, a number, an absent path and an empty one | `get` returns array, number, `undefined`, `null` | n/a |
| CT-12 | `context.pushInput("abc")` in a module | `input == "abc"`, `caretPos == 3`, `segments` is an array | n/a |
| CT-12b | C++ calls `engine_->ProcessKey(KeyEvent("a"))`, then the module reads `context.commitHistory` | an array whose last entry is `{ type: "thru", text: "a" }`; a copy, so writing to it changes nothing | n/a |
| CT-13 | module state keeps a handle; its component is destroyed; a second component calls through it | defined expiry error, no crash | n/a |
| CT-14 | a module walks the documented `Context`, `Schema` and `rime` surface, calling each read | every documented read exists and returns the documented type; the absent names in SL-03/SL-04 and `confirmPreviousSelection` are missing | n/a |
| CT-14b | a translator calls `setInput`; a processor calls the same method | the processor call runs; the translator call throws an error naming the entry | n/a |
| CT-15 | schema specifiers `*marked`, `./marked.js`, `sub/marked` resolve one module, each with a different identity | identity is `marked`, `marked`, `sub/marked`; `create({name})`, `<name>/enabled` and the default candidate `type` all use it; `*` logs one warning and never reaches any of them | n/a |
| CT-16 | a filter adds a tag to `context.segment` | the next translator's segment has that tag | n/a |
| CT-17 | a component subscribes to `commit`, is destroyed, then a commit happens | the callback does not run; no crash, no leak | n/a |
| CT-17b | a `commit` callback throws | the throw is logged and does not escape into rime; later messages still work | n/a |

Notes:

- **CT-01** is observed through the log because the fallback is already correct.
  The check reuses what `ConsoleOutputReachesTheLog` does and skips when logging
  is off or no log directory exists.
- **CT-02/03** are the tee at both ends of the cache: consume one, consume all.
  Not redundant.
- **CT-04/04b/04c/05/09b** depend on the view shape. `Object.keys` empty and
  spread yielding `{}` are the same fact; `with()` must return a view, not a
  spec, or the candidate is rebuilt and learning lost.
- **CT-11** needs setup written from C++ (`SetItem` with a `ConfigList` and a
  `ConfigValue`), because the fixture's schema config starts empty. Both are
  exported.
- **CT-12b** pushes a record through `Engine::ProcessKey` rather than through
  `CommitHistory::Push`, which is not exported. The engine does it internally,
  so the test still runs on Windows and over `rime.lib`.
- **CT-14** is one table-driven case rather than one test per member, so breadth
  stays cheap to cover: it asserts presence and return type, and that the names
  in SL-03/SL-04 are still absent. It is the test that a new member has to
  touch, which is what growth rule 1 means in practice.
- **CT-14b** covers per-entry gating, which the surface walk cannot: the same
  `Context` class is handed to every entry, so only calling the method shows
  whether the check works. It is the test for "processor only", not for the
  member existing. `refreshNonConfirmedComposition` is the exception and must
  *not* throw from a filter, which CT-16 covers by using it in one.
- **CT-15** is the naming rule, and it has to check three consumers at once
  because the bug it prevents is the identity leaking into config, `type` and
  logs independently. Each specifier is loaded and the assertion reads all
  three.
- **CT-16** proves the segment view is live rather than a copy: a copy would
  pass every read and fail this.
- **CT-17/17b** cover the promise that subscriptions die with the component and
  cannot throw into rime. A leak would show up in the existing GC test, but not
  the "callback still fires after destroy" failure.
- **CT-04d** is the other half of the rule: a serialisation boundary means data.

The view shape was checked against node 26 before being written down: with
fields as prototype getters, `Object.keys` and for-in are empty,
`JSON.stringify` calls `toJSON`, destructuring works, spread gives `{}`. `Date`,
`Map`, DOM nodes and PostCSS nodes behave the same way, which is why the design
follows the platform rather than inventing an exception.

For quickjs-ng: register the class with `DefineClass`, define the fields as
`JS_DefinePropertyGetSet` entries on the prototype without
`JS_PROP_ENUMERABLE`, make `with` and `toJSON` ordinary methods, and freeze the
instance.

## Surface tests

These read the running objects from a module. They name internals on purpose:
this is where adding a name gets reviewed.

| ID | Assertion |
| --- | --- |
| SL-01 | `rime` exports exactly `Context`, `Config`, `Schema`, `Engine`, `apiVersion` |
| SL-02 | `Config` has none of `save`, `load`, `saveToFile`, `loadFromFile`, `getItem`, `setItem`, `getValue`, `setValue`, `getList`, `getMap`, `setList`, `setMap` |
| SL-03 | `Engine` has none of `applySchema`, `activeEngine`, `compose`, `create` |
| SL-04 | `Context` has none of `composition`, `setComposition`, `segmentation`, `menu`, `memory`, `dictionary`, `userDictionary`, `confirmPreviousSelection`, any notifier accessor, or `connection` |
| SL-05 | A view has no own string keys; its readable fields are exactly `{text, comment, preedit, quality, type, start, end}`; its own methods are `with` and `toJSON`; none of `toPhrase`, `toSentence`, `getGenuine`, `getGenuineCandidates`, `append`, `toShadowCandidate`, `toUniquifiedCandidate`, `dynamicType`; the class is not exported |
| SL-06 | `new Config()`, `new Engine()`, `new Schema()`, `new Context()` each throw |

All six pass on v1 and are committed before any v2 work, so the change cannot
drift.

## Gating

| Group | Tests | When |
| --- | --- | --- |
| Green on v1 | SL-01..SL-06, CT-04d | Commit first; they pin what must not grow |
| Needs v2 surface | CT-10..CT-14, CT-14b, CT-15..CT-17b, CT-12b, `apiVersion` in SL-01 | Gate on `rime.apiVersion` until it lands |
| Fails on v1 | CT-01..CT-05, CT-04b, CT-04c, CT-09, CT-09b | Commit with the fix, never before |

A gated test skips while the version is absent, and the gate is removed when
that version becomes the baseline. A gate that outlives its version is how
acceptance tests quietly stop testing.

## Mutation checks

Break the implementation, confirm the named test fails.

| Test | Break this |
| --- | --- |
| CT-01 | build a `JsTranslation` whenever the handler result is not an empty `Value` |
| CT-02 | return the script's output directly instead of replaying the cache |
| CT-03 | replay only when the cache is empty |
| CT-04 | build every yielded value with `New<SimpleCandidate>` |
| CT-04b | define the fields as own enumerable properties |
| CT-04c | accept a plain object without `text` as a candidate |
| CT-04d | keep a JSON round trip bound to the original candidate |
| CT-05 | have `with()` return a plain spec |
| CT-09b | let `with()` override `start` |
| CT-06 | treat an undefined filter result as an empty translation |
| CT-12b | return the history newest-first, or return the live list instead of a copy |
| CT-14 | add `composition`, `menu`, `setComposition` or `confirmPreviousSelection` to `Context` |
| CT-14b | drop the entry-kind check from processor-only methods |
| CT-15 | use `ticket.name_space` raw, as v1 does |
| CT-16 | hand the handler a copy of the segment instead of the live one |
| CT-17 | keep subscriptions alive after the component is destroyed |
| CT-17b | let a callback's exception propagate out of the signal |
| SL-02 | add `saveToFile` to `Config` |

## Order

1. Move the log helpers and add `Collect`; no behaviour change.
2. Add `test/contract_test.cc` with SL-01..SL-06; confirm green on v1.
3. Reproduce the failing group locally; keep it uncommitted.
4. Land each fix with its test: views (CT-04/04b/04c/04d/05/09b), filter tee
   (CT-02/03), `undefined` result (CT-01). Views first, because they change the
   shape the tee carries. This also changes
   `sample/js/drop_short_filter.js` and
   `FilterConsumesTranslationAndAddsComment` to `with()`.
5. Add the gated tests as the surface lands.

Adding the file means one edit to `test/CMakeLists.txt` (add it to
`rime-js-gear-test`). Do not run `clang-format` on that file.

Everything runs in the existing target in about a second.

## Not checked

- Exact log wording, except the absence of one failure line in CT-01.
- Dictionary or user-dict contents; the learning probe stands in.
- Internal C++ names, except in the surface tests, where they are the subject.
- `js_formatter`/`js_grammar`, events and shared state: absent from the
  contract, so they must not appear as accidental surface.
