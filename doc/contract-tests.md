# Contract tests

Status: implemented. Behaviour tests are in `test/contract_test.cc`, surface
tests in `test/gear_api_test.cc`, and `test/schema_test.cc` composes a whole
schema through the plugin. Corpus-specific ports are kept outside this
repository in `lua-ports/`; the samples and neutral tests here show the same
capabilities without making one schema's files part of the plugin. No test is
gated; all run unconditionally.

The tests do two jobs:

- lock the surface, so adding a name is a deliberate act;
- pin the behaviour the API promises.

Both are cheap: nothing here needs a deployed dictionary or a session, only one
gear driven over a hand-built translation.

## Harness

Reuse `test/gear_fixture.h` (`GearTest`). Helpers in the test tree:

- `Texts()` and `Comments()`, walking a translation the way `Menu` does;
- `CommitHistoryText()`, because `CommitHistory::repr()` is not exported;
- `NewestInfoLog()`, `ReadFile()` and `LogHas()` in `test/log_file.h`, for
  assertions that need a log line.

Behaviour tests drive gears directly: `filter.Apply(source, &candidates)` over a
hand-built `FifoTranslation`, or `translator.Query(input, segment)`. No menu, no
engine run. `SchemaTest` is the exception: it composes a real schema, because
its subject is the plugin's wiring rather than one gear.

Do not use `rime/log_sink.h`: `SetLogSink` exists only on `logging-remake`, not
on upstream `master`, which is what CI builds against.

Each test process uses its own data and log directory
(`rime-js-test-env-<pid>`), so several binaries can run at once. The log helper
also filters by the current pid, because a log directory may still be shared.

### Console smoke

`test/console-smoke.sh <build-dir>` runs rime's own `rime_api_console` against
the built plugin. It deploys a schema from a temporary working directory, loads
`librime-js` from `rime-plugins/`, and checks a translator, a filter, a
processor, a key binding and a segmentor through real sessions and commits.

It needs a build with `ENABLE_EXTERNAL_PLUGINS=ON` and `rime_api_console`; with
both present, `ctest -R rime-js` registers `rime-js-console-smoke` automatically.
Console input is a key sequence, so named keys need braces: `{space}`, `{F4}`,
not `space`.

### fcitx5 smoke

`test/fcitx5-smoke.py` starts a private fcitx5 session, asks the fcitx5-rime
addon for a Rime input context, selects `rime`, and types `date` through
`org.fcitx.Fcitx.InputContext1.ProcessKeyEvent`. It asserts that fcitx5 commits
the date from the shipped `date_translator.js` with a filter rewrite, and
checks that fcitx5 loaded the `librime` from the build being tested.

The test uses the DBus frontend, so it needs no display server, but it does
need fcitx5, the fcitx5-rime addon, `dbus-run-session`, Python D-Bus and
PyGObject. When those are present, `ctest -R rime-js` registers
`rime-js-fcitx5-smoke`; otherwise the test is skipped. It is a real frontend
session, not a replacement for trying a desktop input method in a GUI app.

### The learning probe

`ProcessSegmentOnCommit` decides learnability with

```cpp
auto phrase = As<Phrase>(Candidate::GetGenuineCandidate(seg.GetSelectedCandidate()));
bool recognized = Language::intelligible(phrase, this);
```

`FilterKeepsTheSameCandidate` asserts the first half: a filter yields an
upstream `Phrase` unchanged, so `As<Phrase>(Candidate::GetGenuineCandidate(...))`
must still hold and the pointer must be the same object.

This is the exact predicate learning uses, so a `SimpleCandidate` fails it. It
needs no dictionary, deployment or `Memory`; `Language` stays null, because the
question is identity, not a user-dict write. It links on exported symbols only:
`FifoTranslation` and `GetGenuineCandidate` are `RIME_DLL`, and `Phrase` and
`DictEntry` are header-inline.

`UserDictionaryLearnsAndLooksUp` covers the explicit user-dictionary facade:
learn, lookup, forget, and lookup again, against a temporary user database.
`ProjectionAppliesRules` covers the compiled spelling-algebra value.

## Behaviour tests

| ID | Test | Asserts |
| --- | --- | --- |
| CT-01 | `TranslatorThatDeclinesIsNotAnError` | a translator that yields nothing returns null, and the log has no failure line |
| CT-02 | `FilterReplaysWhatTheScriptConsumed` | a filter that yields one candidate then throws still gives all three, in order |
| CT-03 | `FilterReplaysAfterReadingAhead` | the same, after consuming the whole upstream first |
| CT-03b | `ReadingOnPicksUpWhereTheLastLoopStopped` | a second loop over the argument continues rather than restarting |
| CT-04 | `FilterKeepsTheSameCandidate` | a yielded phrase is the same object, and is still a `Phrase` under learning's predicate |
| CT-04b | `CandidateViewHasNoOwnFields` | `Object.keys` is empty; `JSON.stringify` gives the seven data fields, without `source` |
| CT-04c | `SpreadCandidateIsRefused` | `{ ...candidate }` ends the round with an error naming `with()` |
| CT-04d | `JsonRoundTripMakesANewCandidate` | `JSON.parse(JSON.stringify(candidate))` is accepted as data, and is not the original |
| CT-05 | `WithKeepsIdentityAndOverridesOnlyItsFields` | `with()` keeps the object, overrides what it is given, leaves the rest |
| CT-06 | `FilterWithoutAResultLeavesTheUpstreamAlone` | returning `undefined` is not an error |
| CT-07 | `FilterResultThatIsNotATranslationLeavesTheUpstreamAlone` | returning a number is logged and falls back, without crashing |
| CT-08 | `PartialTranslationKeepsWhatWasYielded` | a translator that throws mid-stream keeps what it served |
| CT-09 | `ViewFromAnEarlierRoundIsNotLive` | a view kept past its call fails with a defined error |
| CT-09b | `WithRefusesFieldsItCannotOwn` | `with({ start })` throws; `with({})` and `with({ comment })` work |
| CT-09c | `WithCanRelabelAndKeepsWhereItCameFrom` | `with({ type })` relabels the candidate rime sees, and `GetGenuineCandidate` still reports the original type |
| CT-09d | `SourceIsTheOriginalTypeBehindARelabel` | after `with({ type })`, the view reads the new `type` and the old `source` |
| CT-10 | `AssigningToAViewFieldThrows` | `c.comment = "x"` throws instead of doing nothing |
| CT-11 | `ConfigValuesComeBackAsData` | `get` returns a list, a map, a number, `undefined` and `null` as documented, recursively |
| CT-12 | `ContextReadsTheComposition` | `input`, `caretPos` and `segments` describe the composition |
| CT-12b | `CommitHistoryIsACopy` | a key press reaches `commitHistory`, and writing to the copy changes nothing |
| CT-12c | `ConfirmedPosEndsAtTheLastAcceptedSegment` | `confirmedPos` is the end of the last selected/confirmed segment and ignores what follows |
| CT-13 | `HandleKeptPastTheComponentIsRefused` | a handle used after its component died fails with a defined error |
| CT-13b | `ConfigPathsNameAListEntryTheWayRimeDoes` | `key_binder/bindings/@0/accept` reads through both `getString` and `get`, and a bare `0` reads through `get` |
| CT-13c | `ParseKeyUsesRimeKeyNames` | `parseKey("`")` and `parseKey("grave")` agree, `space` is 0x20, a chord reports `ctrl`, and garbage is `null` |
| CT-13d | `ParseSequenceUsesRimeSyntax` | `parseSequence` expands bare characters, braced names and chords, and rejects a bad name |
| CT-14 | `EveryContextMemberHasTheDocumentedType` | every documented read, action and config member exists and returns its documented type |
| CT-14b | `ProcessorOnlyMembersAreGated`, `ProcessorReachesEveryGatedMember` | the same member throws from a translator and runs from a processor; refresh/clear also run from an option callback |
| CT-15 | `IdentityComesFromTheResolvedPath` | explicit and nested spellings give the documented identities, in config, `type` and `create({ name })` |
| CT-16 | `SegmentViewWritesThrough` | a tag added to `context.segment` is on the segment afterwards |
| CT-16b | `GetCandidateAtReadsTheMenu` | `segment.getCandidateAt(i)` returns the candidate at `i` and `null` past the end |
| CT-16c | `CompositionOwnsHasFinishedComposition` | the predicate is on the composition view and agrees with the segment statuses |
| CT-17 | `SubscriptionsDieWithTheComponent` | a subscription stops firing when its component is destroyed |
| CT-17b | `SubscriptionCallbackErrorsAreContained` | a throwing callback is logged and does not escape into rime |
| CT-17c | `TranslatorCanSubscribeWhileItRuns` | a subscription made by a translation body is kept, and still fires |
| CT-18 | `EveryEventNameCanBeSubscribed` | every documented event name is accepted, `on()` returns an `off()`, and an unknown name throws |
| CT-19 | `OffsetsAreStringIndicesNotBytes`, `CandidateOffsetsAreStringIndices` | CJK input and candidate ranges use JS string indices |
| CT-20 | `ComponentsOfOneEngineShareState`, `SharedStateHasNoPrototype`, `SharedStateGoesAwayWithTheLastComponent`, `EnginesDoNotShareState` | the components of one engine share one `engine.shared`, which has no prototype, is dropped with the last of them, and stays invisible to another engine |
| CT-21 | `StoreKeepsValuesAcrossComponents`, `StoreHandlesOpenedTogetherShareTheData` | a store write is visible to a later component, a delete sticks, and JSON values and keys survive |
| CT-21b | `StoreRejectsValuesThatAreNotJson`, `StoreEntriesArePrototypeFree` | a function or a cycle throws when it is set; `entries()` has no prototype and treats `__proto__` as data |
| CT-22 | `EventCallbackCanRefreshComposition`, `UpdateCallbackCannotRefreshComposition` | an option callback can refresh, while an update callback and a translator get the boundary error |
| CT-23 | `CompositionViewReadsTheSegmentation` | `context.composition` reports its empty flag, segment count, back segment, and current range without exposing mutation |
| CT-23b | `CandidateSyllablesComeFromTheSyllabifier`, `CandidateSyllablesSurviveAShadow`, `CompositionSyllablesUnionTheSelectedCandidates` | a `Phrase` reports its syllabifier's vertices, a shadow keeps them, a `Phrase` without one is `null`, and a composition unions the selected candidates with the segment bounds |
| CT-24 | `BareNameResolvesInTheSchemaDirectory`, `SchemaScopeOutranksTheUserRoot`, `UserFileOverridesTheSharedFileAtTheSameScope` | a bare name resolves in the schema directory first, scope beats root, and a user file overrides a shared file at the same scope |
| CT-24b | `ExplicitPathCanReachAnotherSchemaDirectory`, `AliasReplacesTheDefaultConfigNamespace`, `AliasNamesTheFilterTagsSection` | an explicit path is root-relative and can borrow another schema's file; an alias replaces the config namespace used by `create` and by the filter tags |
| CT-24c | `LeadingStarIsNotACompatibilityPrefix` | a leading `*` is part of the name, not a Lua compatibility prefix, and produces no warning |

Notes:

- **CT-01** is observed through the log because returning nothing is already
  correct; the failure mode is a complaint about a non-iterable result.
- **CT-02/03** cover both ends of the replay: part consumed and all consumed.
  **CT-03b** pins that a second loop continues, which is what a script ported
  from Lua expects.
- **CT-04/04b/04c/05/09b** depend on the view shape. An empty `Object.keys` and
  a spread that yields `{}` are the same fact. `with()` must return a view, not
  a plain spec, or the candidate is rebuilt and learning is lost.
- **CT-11** writes its setup from C++ (`SetItem` with a `ConfigList` and a
  `ConfigValue`), because the fixture's schema config starts empty. A map is
  read through the C API, because the C++ iterator is not exported from a shared
  rime, and the test reads a nested map to pin that path.
- **CT-12b** pushes a record through `Engine::ProcessKey` rather than through
  `CommitHistory::Push`, which is not exported. The engine does it internally,
  so the test also runs on Windows and over `rime.lib`.
- **CT-14** is one table-driven case rather than one test per member, so breadth
  stays cheap. It is the test a new member has to touch.
- **CT-14b** covers per-entry gating, which the surface walk cannot: the same
  `Context` class is handed to every entry, so only calling the method shows
  whether the check works.
- **CT-22** covers the one boundary where `refreshNonConfirmedComposition` is
  allowed outside a processor: an option/property callback.
- **CT-15** checks the consumers at once, because the bug it prevents is the
  identity leaking into `type` and logs, or the namespace into config.
- **CT-17/17b** cover the promise that subscriptions die with the component and
  cannot throw into rime. **CT-17c** covers the other half: a handler body that
  runs later than the call that started it can still subscribe.

The view shape follows the platform: fields are prototype getters, so
`Object.keys` and `for-in` are empty, `JSON.stringify` calls `toJSON`,
destructuring works, and spread gives `{}`. `Date`, `Map` and DOM nodes behave
the same way. The implementation defines the fields with
`JS_DefinePropertyGetSet` without flags (non-enumerable), installs `with` and
`toJSON` as non-enumerable methods, and freezes the instance.

## Surface tests

These read the running objects from a module. They name internals on purpose:
this is where adding a name gets reviewed.

| ID | Assertion |
| --- | --- |
| SL-01 | `rime` exports exactly `Context`, `Config`, `Schema`, `Engine`, `Candidate`, `Segment`, `Composition`, `Subscription`, `Dictionary`, `Reverse`, `Store`, `UserDictionary`, `Projection`, `Processor`, `Translator`, `apiVersion`, `version`, `parseKey`, `parseSequence`, `userDataDir`, `sharedDataDir`, `userId`, `syncDir`, `distribution`, `dictionary`, `reverse`, `reverseFile`, `store`, `userDictionary`, `projection` |
| SL-02 | `Config` has none of `save`, `load`, `saveToFile`, `loadFromFile`, `getItem`, `setItem`, `getValue`, `setValue`, `getList`, `getMap`, `setList`, `setMap` |
| SL-03 | `Engine` has none of `activeEngine`, `compose`, `create` |
| SL-04 | `Context` has none of `setComposition`, `segmentation`, `menu`, `memory`, `dictionary`, `userDictionary`, `getConfirmedPosition`, `getCandidate`, `hasFinishedComposition`, `confirmPreviousSelection`, any notifier accessor, or `connection` |
| SL-05 | A view has no own keys and no enumerable surface; its prototype holds exactly the nine fields, `with`, `toJSON` and `constructor`; it is frozen; `with()` accepts `text`, `comment`, `type`, `preedit` and `quality`; `source` is a field but not part of the serialised data; none of `toPhrase`, `toSentence`, `getGenuine`, `getGenuineCandidates`, `append`, `toShadowCandidate`, `toUniquifiedCandidate`, `dynamicType`; `new Candidate()` throws |
| SL-06 | `new Context()`, `new Config()`, `new Schema()`, `new Engine()`, `new Composition()`, `new UserDictionary()`, `new Projection()` each throw |

SL-01..SL-04 are `RimeModuleExportsTypes` and `UndocumentedNamesAreUnreachable`;
SL-05 is `CandidateViewHasExactlyTheDocumentedShape`; SL-06 is
`RimeModuleExportsTypes`.

## Mutation checks

Break the implementation, confirm the named test fails. These were run as the
tests landed; the last two when the surface was locked.

| Test | Break this |
| --- | --- |
| CT-01 | return a translation whenever the handler result is not an empty `Value` |
| CT-02 | return the script's output directly instead of the replay |
| CT-03 | replay only when the upstream is empty |
| CT-04 | build every yielded value with `New<SimpleCandidate>` |
| CT-04b | define the fields as own properties |
| CT-04c | accept a plain object without `text` as a candidate |
| CT-04d | keep a JSON round trip bound to the original candidate |
| CT-05 | have `with()` return a plain spec |
| CT-06 | treat an undefined filter result as an empty translation |
| CT-09b | let `with()` override `start` |
| CT-11 | make `ItemToValue` throw for a map, or convert only its first level |
| CT-12b | return the history newest-first, or return the live list instead of a copy |
| CT-12c | return the last segment's end whatever its status |
| CT-13d | split a sequence on `{`/`}` in the plugin instead of asking rime |
| CT-14 | add `menu`, `setComposition` or `confirmPreviousSelection` to `Context` |
| CT-14b | drop the entry-kind check from processor-only methods |
| CT-15 | derive the identity from the raw specifier instead of the resolved path |
| CT-16 | hand the handler a copy of the segment instead of the live one |
| CT-16b | read the selected candidate instead of the requested index |
| CT-16c | compute the predicate from the last segment without skipping the trailing zero-length one |
| CT-17 | keep subscriptions alive after the component is destroyed |
| CT-17b | let a callback's exception propagate out of the signal |
| CT-17c | refuse `on()` once the handler has returned |
| SL-02 | add `saveToFile` to `Config` |
| SL-05 | make the prototype fields enumerable, or drop the freeze |
| CT-19 | report candidate or segment offsets as UTF-8 bytes |
| CT-20 | give each component a fresh `engine.shared` object, or keep one after its last component is gone |
| CT-21 | skip the store write, or keep a deleted key |
| CT-21b | accept a function or a cycle as a store value, or build `entries()` on `Object.prototype` |
| CT-22 | make a translator refresh the composition, or let an update callback do it |
| CT-23 | return the context's last segment instead of the composition's back segment |

## Not checked

- Exact log wording, except the absence of one failure line in CT-01.
- Dictionary or user-dict contents; the learning probe stands in.
- Internal C++ names, except in the surface tests, where they are the subject.
- `js_formatter`/`js_grammar` and shared state: absent from the contract, so
  they must not appear as accidental surface.
