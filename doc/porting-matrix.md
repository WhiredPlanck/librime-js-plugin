# Porting matrix

This is the capability view of the porting review in
[`doc/porting.md`](porting.md). It answers one question: when a script from one
of the three corpora reaches for something, is that thing in the v2 contract,
is it a deliberate omission, or is it a script construction that should stay
outside?

The component counts and the per-component verdicts stay in `porting.md`
(39 of 57 components expressible). This page records the shared capabilities
those components use, so a new port can be checked with a row rather than by
re-reading the corpus.

## Shared capabilities

| Capability | rime-ice | sbsrf | Wanxiang | v2 surface |
| --- | --- | --- | --- | --- |
| Read the typed input, caret, preedit, selected candidate, commit text | yes | yes | yes | `context` reads and `getPreedit`/`getCandidatePreview` |
| Read the last segment and walk segments | yes | yes | yes | `context.segment`, `context.segments`, `context.composition` |
| Read the whole composition's back/empty/current range | occasional | yes | yes | `context.composition` (`segments`, `back`, `empty`, `currentStart`, `currentEnd`) |
| Rewrite a candidate's text, comment or spelling | yes | yes | yes | `candidate.with({ text, comment, preedit })` |
| Reorder or suppress candidates while reading ahead | yes | yes | yes | the filter's forward-only translation argument |
| Read nested schema config (lists, maps, lists of maps) | yes | yes | yes | `config.get(path)`, typed getters |
| Keep state between rounds | yes | yes | yes | the `create()` closure |
| Share state between components of one engine | pilot | no | no | `engine.shared` |
| Persistent strings across processes | cold-word list | file-backed tables | user data | `store`, `std` |
| Static dictionary lookup | search | lookup filters | many | `dictionary`, `reverse` |
| User-dictionary lookup and learning | search | no | partial | `userDictionary` |
| Parse a schema key or a `send_sequence` | key binder | key binder | key binder | `parseKey`, `parseSequence` |
| Observe rime events | yes | yes | yes | `context.on(...)` |
| Switch schema or feed a key back | pilots | no | yes | `engine.applySchema`, `engine.processKey` |
| Make a candidate from a dictionary entry | no | no | no | out of scope: no dictionary-entry type |
| Read `composition:spans()` | no | no | yes | out of scope: not in core librime |
| Construct a built-in component | no | ascii/selector/popping | custom_phrase | out of scope: hands the script the engine |

## What changed with the composition view

`context.composition` closes the common gap in all three corpora: scripts can
now ask whether the composition is empty, walk every segment, and read its last
segment and current range without receiving `Composition` itself. It does not
make `spans()` portable, and it does not expose a menu or a composition
setter.

The view is read-only and uses the same segment views as `context.segments`.
A port that used Lua's `composition:back()` becomes `context.composition.back`;
`composition:empty()` becomes `context.composition.empty`;
`composition:toSegmentation():get_segments()` becomes
`context.composition.segments`. The accepted prefix remains
`context.confirmedPos`.

## Next candidates for validation

These are useful next ports because they exercise the composition view without
requiring a dictionary layer or a built-in component:

| Corpus | Script | Why |
| --- | --- | --- |
| sbsrf | `key_binder` (already ported) | its `composition:back()` use maps directly to `composition.back` |
| sbsrf | `sp_editor` (already ported) | its `toSegmentation():get_segments()` use maps directly to `composition.segments` |

`super_tips` also reads the back segment, but it opens a database in `init`, so
it is not a fit for a composition-only validation pass. The point of switching
these existing ports is to check that the view returns the same objects and
ranges as `context.segments` and `context.segment`, not just that a new script
loads.

A port is only a validation if the original behaviour is checked; a script
that merely loads does not prove the view's semantics. The sbsrf and Wanxiang
port tests are the pattern: compare the decisions, not only the output text.
