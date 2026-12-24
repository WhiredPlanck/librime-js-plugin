# Contract tests

English | [简体中文](contract-tests.zh-CN.md)

The contract tests live in three places:

- `test/contract_test.cc`: behaviour tests.
- `test/gear_api_test.cc`: surface tests.
- `test/schema_test.cc`: composes a whole schema through the plugin.

Full corpus-specific ports live outside this repository in `lua-ports/`. This
repository keeps representative samples and neutral tests so no schema's files
become part of the plugin. Nothing is gated; every test runs unconditionally.

## Writing behaviour tests

Reuse `test/gear_fixture.h` (`GearTest`). Helpers in the test tree include:

- `Texts()` and `Comments()`, walking a translation the way `Menu` does.
- `CommitHistoryText()`, because `CommitHistory::repr()` is not exported.
- `NewestInfoLog()`, `ReadFile()` and `LogHas()` in `test/log_file.h`, for
  assertions that need a log line.

Behaviour tests drive gears directly, for example
`filter.Apply(source, &candidates)` over a hand-built `FifoTranslation`, or
`translator.Query(input, segment)`. They need no menu, deployed dictionary or
session. `SchemaTest` is the exception: it composes a real schema because its
subject is the plugin's wiring rather than one gear.

Do not use `rime/log_sink.h`. `SetLogSink` exists only on `logging-remake`, not
on upstream `master`, which CI builds against.

Each test process uses its own data and log directory
(`rime-js-test-env-<pid>`), so several binaries can run at once. The log helper
also filters by the current pid because a log directory may still be shared.

## Behaviour coverage

### Results and candidate streams

| ID | Test | Asserts |
| --- | --- | --- |
| CT-01 | `TranslatorThatDeclinesIsNotAnError` | a translator that yields nothing returns null, and the log has no failure line |
| CT-02 | `FilterReplaysWhatTheScriptConsumed` | a filter that yields one candidate then throws still gives all three, in order |
| CT-03 | `FilterReplaysAfterReadingAhead` | the same after consuming the whole upstream first |
| CT-03b | `ReadingOnPicksUpWhereTheLastLoopStopped` | a second loop over the argument continues rather than restarting |
| CT-06 | `FilterWithoutAResultLeavesTheUpstreamAlone` | returning `undefined` is not an error |
| CT-07 | `FilterResultThatIsNotATranslationLeavesTheUpstreamAlone` | returning a number is logged and falls back without crashing |
| CT-08 | `PartialTranslationKeepsWhatWasYielded` | a translator that throws after yielding keeps what it already served |

CT-02 and CT-03 cover both ends of replay: part of the upstream consumed and all
of it consumed. CT-08 covers the translator half: candidates already served are
kept and later output stops.

### Candidate identity and views

| ID | Test | Asserts |
| --- | --- | --- |
| CT-04 | `FilterKeepsTheSameCandidate` | a yielded phrase is the same object and still passes learning's `Phrase` check |
| CT-04b | `CandidateViewHasNoOwnFields` | `Object.keys` is empty; `JSON.stringify` gives the seven data fields without `source` |
| CT-04c | `SpreadCandidateIsRefused` | `{ ...candidate }` ends the round with an error naming `with()` |
| CT-04d | `JsonRoundTripMakesANewCandidate` | `JSON.parse(JSON.stringify(candidate))` is accepted as data and is not the original |
| CT-05 | `WithKeepsIdentityAndOverridesOnlyItsFields` | `with()` keeps the object, overrides what it is given and leaves the rest |
| CT-09 | `ViewFromAnEarlierRoundIsNotLive` | a view kept past its call fails with a defined error |
| CT-09b | `WithRefusesFieldsItCannotOwn` | `with({ start })` throws; `with({})` and `with({ comment })` work |
| CT-09c | `WithCanRelabelAndKeepsWhereItCameFrom` | `with({ type })` relabels the candidate rime sees, while `GetGenuineCandidate` reports the original type |
| CT-09d | `SourceIsTheOriginalTypeBehindARelabel` | after `with({ type })`, the view reads the new `type` and the old `source` |
| CT-10 | `AssigningToAViewFieldThrows` | `c.comment = "x"` throws instead of doing nothing |
| CT-19 | `OffsetsAreStringIndicesNotBytes`, `CandidateOffsetsAreStringIndices` | CJK input and candidate ranges use JavaScript string indices |
| CT-23b | `CandidateSyllablesComeFromTheSyllabifier`, `CandidateSyllablesSurviveAShadow`, `CompositionSyllablesUnionTheSelectedCandidates` | a `Phrase` reports its syllabifier's vertices, a shadow keeps them, a `Phrase` without one is `null`, and a composition unions selected candidates with segment bounds |

The view shape follows the platform. Fields are prototype getters defined with
`JS_DefinePropertyGetSet` and no flags, so `Object.keys` and `for...in` are
empty, `JSON.stringify` calls `toJSON`, destructuring works, and spread gives
`{}`. `Date`, `Map` and DOM nodes behave the same way. `with` and `toJSON` are
non-enumerable methods, and the instance is frozen.

### Config, context and entry permissions

| ID | Test | Asserts |
| --- | --- | --- |
| CT-11 | `ConfigValuesComeBackAsData` | `get` returns a list, map, number, `undefined` and `null` as documented, recursively |
| CT-12 | `ContextReadsTheComposition` | `input`, `caretPos` and `segments` describe the composition |
| CT-12b | `CommitHistoryIsACopy` | a key press reaches `commitHistory`, and writing to the copy changes nothing |
| CT-12c | `ConfirmedPosEndsAtTheLastAcceptedSegment` | `confirmedPos` is the end of the last selected/confirmed segment and ignores what follows |
| CT-13b | `ConfigPathsNameAListEntryTheWayRimeDoes` | `key_binder/bindings/@0/accept` reads through both `getString` and `get`; a bare `0` reads through `get` |
| CT-14 | `EveryContextMemberHasTheDocumentedType` | every documented read, action and config member exists and returns its documented type |
| CT-14b | `ProcessorOnlyMembersAreGated`, `ProcessorReachesEveryGatedMember` | the same member throws from a translator and runs from a processor; refresh/clear also run from an option callback |
| CT-16 | `SegmentViewWritesThrough` | a tag added to `context.segment` is on the segment afterwards |
| CT-16b | `GetCandidateAtReadsTheMenu` | `segment.getCandidateAt(i)` returns the candidate at `i` and `null` past the end |
| CT-16c | `CompositionOwnsHasFinishedComposition` | the predicate is on the composition view and agrees with segment statuses |
| CT-22 | `EventCallbackCanRefreshComposition`, `UpdateCallbackCannotRefreshComposition` | an option callback can refresh, while an update callback and a translator get the boundary error |
| CT-23 | `CompositionViewReadsTheSegmentation` | `context.composition` reports its empty flag, segment count, back segment and current range without exposing mutation |

CT-11 sets up its fixture from C++ (`SetItem` with a `ConfigList` and a
`ConfigValue`) because the fixture config starts empty. It reads a map through
the C API because the C++ iterator is not exported from a shared rime.

CT-12b pushes a record through `Engine::ProcessKey` rather than
`CommitHistory::Push`, which is not exported. That also keeps the test running
on Windows and over `rime.lib`.

CT-14 is one table-driven case so breadth stays cheap; it is the test a new
member has to touch. CT-14b covers per-entry gating by calling each method,
because every entry receives the same `Context` class. CT-22 covers the one
boundary where `refreshNonConfirmedComposition` is allowed outside a processor:
an option or property callback.

### Modules, events and shared state

| ID | Test | Asserts |
| --- | --- | --- |
| CT-13 | `HandleKeptPastTheComponentIsRefused` | a handle used after its component died fails with a defined error |
| CT-13c | `ParseKeyUsesRimeKeyNames` | `parseKey("`")` and `parseKey("grave")` agree, `space` is `0x20`, a chord reports `ctrl`, and garbage is `null` |
| CT-13d | `ParseSequenceUsesRimeSyntax` | `parseSequence` expands bare characters, braced names and chords, and rejects a bad name |
| CT-15 | `IdentityComesFromTheResolvedPath` | explicit and nested spellings give the documented identities in config, `type` and `create({ name })` |
| CT-17 | `SubscriptionsDieWithTheComponent` | a subscription stops firing when its component is destroyed |
| CT-17b | `SubscriptionCallbackErrorsAreContained` | a throwing callback is logged and does not escape into rime |
| CT-17c | `TranslatorCanSubscribeWhileItRuns` | a subscription made by a translation body is kept and still fires |
| CT-18 | `EveryEventNameCanBeSubscribed` | every documented event name is accepted, `on()` returns an `off()`, and an unknown name throws |
| CT-20 | `ComponentsOfOneEngineShareState`, `SharedStateHasNoPrototype`, `SharedStateGoesAwayWithTheLastComponent`, `EnginesDoNotShareState` | components of one engine share one prototype-less `engine.shared`, dropped with the last component and invisible to another engine |
| CT-21 | `StoreKeepsValuesAcrossComponents`, `StoreHandlesOpenedTogetherShareTheData` | a store write is visible to a later component, a delete sticks, and JSON values and keys survive |
| CT-21b | `StoreRejectsValuesThatAreNotJson`, `StoreEntriesArePrototypeFree` | a function or cycle throws when set; `entries()` has no prototype and treats `__proto__` as data |
| CT-24 | `BareNameResolvesInTheSchemaDirectory`, `SchemaScopeOutranksTheUserRoot`, `UserFileOverridesTheSharedFileAtTheSameScope` | a bare name resolves in the schema directory first, scope beats root, and a user file overrides a shared file at the same scope |
| CT-24b | `ExplicitPathCanReachAnotherSchemaDirectory`, `AliasReplacesTheDefaultConfigNamespace`, `AliasNamesTheFilterTagsSection` | an explicit path is root-relative and can borrow another schema's file; an alias replaces the config namespace used by `create` and filter tags |
| CT-24c | `LeadingStarIsNotACompatibilityPrefix` | a leading `*` is part of the name, not a Lua compatibility prefix, and produces no warning |

## Learning probe

Rime's `ProcessSegmentOnCommit` decides learnability with:

```cpp
auto phrase = As<Phrase>(Candidate::GetGenuineCandidate(seg.GetSelectedCandidate()));
bool recognized = Language::intelligible(phrase, this);
```

`FilterKeepsTheSameCandidate` asserts the first half: a filter yields an
upstream `Phrase` unchanged, so `As<Phrase>(Candidate::GetGenuineCandidate(...))`
still succeeds and the pointer is the same object. A `SimpleCandidate` fails
this check.

The probe needs no dictionary, deployment or `Memory`; `Language` stays null
because the question is identity, not a user-dictionary write. `FifoTranslation`
and `GetGenuineCandidate` are `RIME_DLL`, and `Phrase` and `DictEntry` are
header-inline, so the test links on exported symbols only.

`UserDictionaryLearnsAndLooksUp` covers the explicit user-dictionary facade:
learn, lookup, forget and lookup again against a temporary database.
`ProjectionAppliesRules` covers the compiled spelling-algebra value.

## Surface tests

These read running objects from a module and deliberately name internals.

| ID | Assertion |
| --- | --- |
| SL-01 | `rime` exports exactly `Context`, `Config`, `Schema`, `Engine`, `Candidate`, `Segment`, `Composition`, `Subscription`, `Dictionary`, `Reverse`, `Store`, `UserDictionary`, `Projection`, `Processor`, `Translator`, `apiVersion`, `version`, `parseKey`, `parseSequence`, `userDataDir`, `sharedDataDir`, `userId`, `syncDir`, `distribution`, `dictionary`, `reverse`, `reverseFile`, `store`, `userDictionary`, `projection` |
| SL-02 | `Config` has none of `save`, `load`, `saveToFile`, `loadFromFile`, `getItem`, `setItem`, `getValue`, `setValue`, `getList`, `getMap`, `setList`, `setMap` |
| SL-03 | `Engine` has none of `activeEngine`, `compose`, `create` |
| SL-04 | `Context` has none of `setComposition`, `segmentation`, `menu`, `memory`, `dictionary`, `userDictionary`, `getConfirmedPosition`, `getCandidate`, `hasFinishedComposition`, `confirmPreviousSelection`, any notifier accessor, or `connection` |
| SL-05 | A view has no own keys or enumerable surface; its prototype holds exactly the nine fields, `with`, `toJSON` and `constructor`; it is frozen; `with()` accepts `text`, `comment`, `type`, `preedit` and `quality`; `source` is a field but not serialised; none of `toPhrase`, `toSentence`, `getGenuine`, `getGenuineCandidates`, `append`, `toShadowCandidate`, `toUniquifiedCandidate`, `dynamicType`; `new Candidate()` throws |
| SL-06 | `new Context()`, `new Config()`, `new Schema()`, `new Engine()`, `new Composition()`, `new UserDictionary()`, `new Projection()` each throw |

SL-01 through SL-04 are `RimeModuleExportsTypes` and
`UndocumentedNamesAreUnreachable`; SL-05 is
`CandidateViewHasExactlyTheDocumentedShape`; SL-06 is
`RimeModuleExportsTypes`.

## Smoke tests in real processes

### Console

```bash
test/console-smoke.sh <build-dir>
```

The script deploys a schema from a temporary working directory, loads
`librime-js` from `rime-plugins/` through `rime_api_console`, and checks a
translator, filter, processor, key binding, segmentor and committed text in
real sessions.

It needs `ENABLE_EXTERNAL_PLUGINS=ON` and `rime_api_console`; when both are
present, `ctest -R rime-js` registers `rime-js-console-smoke` automatically.
Console input is a key sequence, so named keys need braces: `{space}` and
`{F4}`, not `space`.

### fcitx5

`test/fcitx5-smoke.py` starts a private fcitx5 session, asks the fcitx5-rime
addon for a Rime input context, selects `rime`, and types `date` through
`org.fcitx.Fcitx.InputContext1.ProcessKeyEvent`.

It asserts that fcitx5 commits the date produced by `date_translator.js` and
rewritten by a filter, and that fcitx5 loaded the `librime` from the build
under test.

The test uses the D-Bus frontend and needs no display server, but requires
fcitx5, fcitx5-rime, `dbus-run-session`, Python D-Bus and PyGObject. When those
are present, `ctest -R rime-js` registers `rime-js-fcitx5-smoke`; otherwise it
is skipped. It does not replace trying a desktop input method in a GUI app.

## Mutation checks

These were run when the tests landed, and again when the surface was locked.
Break the implementation as listed and confirm the named test fails.

| Break this | Expected failure |
| --- | --- |
| Return a translation whenever the handler result is not an empty `Value` | CT-01 |
| Return the script's output directly instead of the replay | CT-02 |
| Replay only when the upstream is empty | CT-03 |
| Build every yielded value with `New<SimpleCandidate>` | CT-04 |
| Define candidate fields as own properties | CT-04b |
| Accept a plain object without `text` as a candidate | CT-04c |
| Keep a JSON round trip bound to the original candidate | CT-04d |
| Have `with()` return a plain spec | CT-05 |
| Treat an `undefined` filter result as an empty translation | CT-06 |
| Let `with()` override `start` | CT-09b |
| Make `ItemToValue` throw for a map, or convert only its first level | CT-11 |
| Return the history newest-first, or return the live list instead of a copy | CT-12b |
| Return the last segment's end whatever its status | CT-12c |
| Split a sequence on `{`/`}` in the plugin instead of asking rime | CT-13d |
| Add `menu`, `setComposition` or `confirmPreviousSelection` to `Context` | CT-14 |
| Drop the entry-kind check from processor-only methods | CT-14b |
| Derive the identity from the raw specifier instead of the resolved path | CT-15 |
| Hand the handler a copy of the segment instead of the live one | CT-16 |
| Read the selected candidate instead of the requested index | CT-16b |
| Compute the predicate from the last segment without skipping the trailing zero-length one | CT-16c |
| Keep subscriptions alive after the component is destroyed | CT-17 |
| Let a callback's exception propagate out of the signal | CT-17b |
| Refuse `on()` once the handler has returned | CT-17c |
| Add `saveToFile` to `Config` | SL-02 |
| Make the prototype fields enumerable, or drop the freeze | SL-05 |
| Report candidate or segment offsets as UTF-8 bytes | CT-19 |
| Give each component a fresh `engine.shared` object, or keep one after its last component is gone | CT-20 |
| Skip the store write, or keep a deleted key | CT-21 |
| Accept a function or a cycle as a store value, or build `entries()` on `Object.prototype` | CT-21b |
| Make a translator refresh the composition, or let an update callback do it | CT-22 |
| Return the context's last segment instead of the composition's back segment | CT-23 |

## Not checked

- Exact log wording, except the absence of one failure line in CT-01.
- Dictionary or user-dict contents; the learning probe stands in.
- Internal C++ names, except in the surface tests, where they are the subject.
- `js_formatter` and `js_grammar`: absent from the contract, so they must not
  appear as accidental surface.
- A cross-component event bus: out of scope, and not part of the contract.
