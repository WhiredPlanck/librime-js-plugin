# Naming

Status: implemented. [`doc/js-api.md`](js-api.md) defines the surface;
[`design.md`](design.md) decides what to expose. This page decides what to call
it.

The API is unreleased, so a wrong name is renamed directly. After 1.0, a rename
follows one deprecation release.

## Rules

1. **Keep rime's name when the concept matches.** CamelCase the C++ name:
   `Context::Commit()` is `commit()`, `Schema::schema_id()` is `schemaId`.
2. **A value is a property, an operation is a method, a predicate keeps is/has.**
   `input()` and `caret_pos()` become `input` and `caretPos`; `Commit()` stays
   `commit()`; a read that builds an object keeps `get` (`getPreedit()`);
   predicates are `isComposing()`, `hasMenu()`.
3. **New semantics, different signatures and host facades get a new name, with
   a mapping.** `Memory` is not a capability; `dictionary()` is. `ConfigItem`
   is not a capability; `config.get()` returns data. The declaration comment
   names the rime concept or says `not in rime`.

A new name is still the shortest noun or verb that says what it does: `with`,
`source`, `genuine`, `store`, `parseKey`.

## One name per concept

Two names for one value are not allowed. A second name is allowed only as a
compatibility shim (`@deprecated`, removed in the next minor) or when the
semantics differ, such as `context.segment` (the call's segment) and
`context.composition.back` (the last segment).

`context.segments` and `composition.segments` use the same word and return the
same array; the first is the short path, the second belongs to the view. That
is not a second name.

## Mapping

| Concept | rime | Exposed |
| --- | --- | --- |
| input, caret | `Context::input()`, `caret_pos()` | `context.input`, `caretPos` |
| accepted prefix | `Segmentation::GetConfirmedPosition()` | `context.confirmedPos` |
| current segment | `Composition::back()` in a call | `context.segment` |
| candidate at index | `Segment::GetCandidateAt()` | `segment.getCandidateAt(i)` |
| finished composition | `Composition::HasFinishedComposition()` | `composition.hasFinishedComposition()` |
| candidate rewrite | no setter | `candidate.with({...})` |
| original kind | shadow / genuine type | `candidate.source` |
| genuine candidate | `Candidate::GetGenuineCandidate()` | `candidate.genuine` |
| dictionary, reverse | `Memory`, `ReverseDb` | `rime.dictionary()`, `rime.reverse()` |
| user dictionary | `UserDictionary` over `UserDb` | `rime.userDictionary()` |
| component-local store | not in rime | `rime.store()` |
| spelling algebra | `Projection` | `rime.projection()` |
| events | `commit_notifier().connect()` | `context.on("commit")` |
| key parsing | `KeyEvent::Parse()`, `KeySequence::Parse()` | `parseKey()`, `parseSequence()` |
| schema switch | `Engine::ApplySchema(Schema*)` | `engine.applySchema(id)` |
| schema identity | `Schema::schema_id()` | `schema.schemaId` |
| preedit, preview | `Context::GetPreedit()`, `GetCandidatePreview()` | `getPreedit()`, `getCandidatePreview()` |

`store` is not a rename of `LevelDb`. `LevelDb` is the backend `UserDb`
selects through `db_class`, carries user-dictionary metadata and transactions,
and is not exported; the script surface stops at `userDictionary()`. `store` is
a component-local JSON store with no rime counterpart.

`dictionary` and `reverse` are the static lifetime: schema data, read-only and
shared by every user. `userDictionary` is the learned lifetime, and `store` is
the component's own state.

Commit, input edits, options and segment fields keep the rime name in
camelCase: `commit`, `pushInput`, `getOption`, `segment.status`.

## Deliberately not rime's

- `context.segment` is the current call's segment, not necessarily the last.
- `candidate.with()` replaces rime's setters and keeps identity.
- `engine.shared`, `engine.processor()` and `engine.translator()` are host
  facilities with no C++ counterpart.
- `context.on()` returns a `Subscription`; rime returns a signals2 connection.

## The declaration file

`contrib/rime.d.ts` records the contract at `apiVersion` 1. A member's comment
names the rime concept where one exists. A deprecated name gets one
`@deprecated` line.

`tools/check-api-coverage.py` compares the declaration with the binding tables;
`ctest -R rime-js-api-coverage` runs it. A name present in only one fails. The
same list lives in `doc/js-api.md` and `test/gear_api_test.cc`, so adding a name
is a change in the binding, the declaration and the document.