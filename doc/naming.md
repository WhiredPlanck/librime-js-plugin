# Naming

English | [简体中文](naming.zh-CN.md)

[`doc/js-api.md`](js-api.md) defines the surface; [`design.md`](design.md)
decides what to expose. This page sets the names.

The plugin is pre-1.0. API v2 ships with 0.4.0; until 1.0, a wrong name is
renamed directly. After 1.0, a rename follows one deprecation release.

## Rules

1. **Keep rime's name when the concept matches.** CamelCase the C++ name:
   `Context::Commit()` becomes `commit()`, and `Schema::schema_id()` becomes
   `schemaId`.

2. **A value is a property, an operation is a method, and a predicate keeps
   `is`/`has`.** `input()` and `caret_pos()` become `input` and `caretPos`;
   `Commit()` stays `commit()`. A read that builds an object keeps `get`, as
   in `getPreedit()`. Predicates are `isComposing()` and `hasMenu()`.

3. **Different semantics, different signatures and host facades get a new
   name, with a mapping.** `Memory` is not the capability exposed here;
   `dictionary()` is. `ConfigItem` is not exposed, and `config.get()` returns
   data. The declaration comment names the rime concept, or says `not in rime`
   when there is none.

A new name should still be the shortest noun or verb that explains the
operation: `with`, `source`, `genuine`, `store`, `parseKey`.

## One name per concept

A value gets one name. The only exceptions are a compatibility shim
(`@deprecated`, removed in the next minor) or genuinely different semantics,
such as `context.segment` for the current call's segment and
`context.composition.back` for the last segment.

`context.segments` and `composition.segments` use the same word and return
arrays of segment views with the same contents. The first is the short path; the
second belongs to the composition view. They are not two names for different
values.

## rime-to-API mapping

| Concept | rime | Exposed name |
| --- | --- | --- |
| input, caret | `Context::input()`, `caret_pos()` | `context.input`, `caretPos` |
| accepted prefix | `Segmentation::GetConfirmedPosition()` | `context.confirmedPos` |
| current segment | `Composition::back()` during a call | `context.segment` |
| candidate at index | `Segment::GetCandidateAt()` | `segment.getCandidateAt(i)` |
| finished composition | `Composition::HasFinishedComposition()` | `composition.hasFinishedComposition()` |
| candidate rewrite | no setter | `candidate.with({...})` |
| original kind | shadow / genuine type | `candidate.source` |
| genuine candidate | `Candidate::GetGenuineCandidate()` | `candidate.genuine` |
| native query range | not in rime | `candidate.queryRange` |
| native candidate class | `Sentence`, `Phrase`, `SimpleCandidate`, `ShadowCandidate`, `UniquifiedCandidate` | `candidate.kind` |
| phrase metadata | `Phrase::language()`, `Phrase::weight()`, `DictEntry::commit_count` | `candidate.phrase` |
| phrase syllable code | `Dictionary::Decode(Phrase::code())` | `dictionary().decode(candidate)` |
| dictionary, reverse | `Memory`, `ReverseDb` | `rime.dictionary()`, `rime.reverse()` |
| user dictionary | `UserDictionary` over `UserDb` | `rime.userDictionary()` |
| learnable candidate | `Phrase` with `Language` | `userDictionary().candidate(spec)` |
| dictionary phrase | `Phrase` with `Language` | `dictionary().candidate(spec)` |
| component-local store | not in rime | `rime.store()` |
| component data directory | not in rime | `rime.componentData()` |
| deployed schema/config snapshot | `Config::Require("schema"/"config")` over `Config` | `rime.schema(id)` |
| YAML config file | `Config::LoadFromFile()`, `Config::SaveToFile()` | `rime.configFile(file)`, `ConfigFile.save()` |
| installation id | `installation.yaml` `installation_id` | `rime.getInstallationId()` |
| spelling algebra | `Projection` | `rime.projection()` |
| OpenCC converter | `Opencc` | `rime.opencc()` |
| events | `commit_notifier().connect()` | `context.on("commit")` |
| empty-input candidates | not in rime (no segment exists on empty input) | `context.showOnEmpty(tags)` |
| key parsing | `KeyEvent::Parse()`, `KeySequence::Parse()` | `parseKey()`, `parseSequence()` |
| schema switch | `Engine::ApplySchema(Schema*)` | `engine.applySchema(id)` |
| schema identity | `Schema::schema_id()` | `schema.schemaId` |
| preedit, preview | `Context::GetPreedit()`, `GetCandidatePreview()` | `getPreedit()`, `getCandidatePreview()` |

Commit, input editing, options and segment fields also keep rime's names in
camelCase: `commit`, `pushInput`, `getOption`, `segment.status`.

`store` and `componentData` are not renames of `LevelDb`. `LevelDb` is the
backend `UserDb` selects through `db_class`; it carries user-dictionary metadata
and transactions, and it is not exported. Scripts stop at `userDictionary()`.
`store` is a component-local JSON store with no rime counterpart.
`componentData` is a component-local file directory, scoped to a schema or the
user, with no rime counterpart; it is named for the capability (private data
files), not for a database implementation.

`dictionary` and `reverse` cover static data: read-only schema data shared by
every user. `userDictionary` holds learned data, while `store` and
`componentData` hold the component's own state. `schema(id)` keeps rime's
schema concept but returns an independent snapshot; dot-prefixed ids read a
top-level config such as `.default`. `configFile(file)` names the file-backed
config capability: `ConfigFile` extends `Config` and adds explicit `save()`.
`getInstallationId()` is a function rather than a property because every call
re-reads `installation.yaml` and may return `null` before deployment; `userId`
stays the deployer snapshot.

## Deliberately not rime's names

- `context.segment` is the current call's segment, not necessarily the last one.
- `candidate.with()` replaces rime's setters while keeping candidate identity.
- `engine.shared`, `engine.processor()` and `engine.translator()` are host
  facilities with no C++ counterpart.
- `userDictionary().candidate(spec)` and `dictionary().candidate(spec)` build a
  native phrase without exposing `Phrase`, `Language` or `DictEntry`.
- `candidate.kind`, `candidate.phrase` and `dictionary().decode(candidate)` are
  read-only views or copies of metadata, not librime objects or handles.
- `schema(id)` is a snapshot factory, not a live `Schema` handle; `configFile()`
  returns an owned config document whose `save()` is explicit.
- `context.on()` returns a `Subscription`; rime returns a signals2 connection.
- `context.showOnEmpty()` can be called only from a `commit` callback. It
  requests a zero-length placeholder segment on the next empty-input update;
  rime has no corresponding action.

## Type declarations and coverage

`contrib/rime.d.ts` records the contract at `apiVersion` 2. A member comment
names the rime concept where one exists; a deprecated name gets one
`@deprecated` line.

`tools/check-api-coverage.py` compares the declaration with the binding tables,
and `ctest -R rime-js-api-coverage` runs it. A name present on only one side
fails. Adding a name means updating the binding, the declaration, `doc/js-api.md`
and `test/gear_api_test.cc`.
