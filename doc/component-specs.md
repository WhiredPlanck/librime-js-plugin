# Component specifications, and what they say about the API

The v2 surface was built by porting existing Lua scripts and adding whatever
they needed. That proves the surface is **sufficient** — the scripts run — but
not that it is **necessary**. A script that reaches for an escape hatch may be
compensating for a host limitation, or working around a flaw in its own design;
copying it into the API makes the flaw part of the contract.

This note is the other half of the check. It writes each component down as a
specification and asks what a specification needs, not what a script happened to
use.

## Method

1. **Write the specification, not the implementation.** For each component:
   what it observes, what it decides, what it emits, what it keeps between
   rounds, and what happens when it fails. `postpone`'s specification is "a word
   already offered first at a shorter code does not come before the new first
   candidate"; it is not "a map from code length to word".
2. **Classify the component.** Only one class can justify new API.
3. **Write a minimal implementation from the specification, without reading the
   Lua.** Then the two differences are measurable:
   - what the minimal version needs and the port needed = over-fitting;
   - what the minimal version needs and v2 lacks = a real gap.
4. **Add the censored cases.** The corpus is what its authors wrote under their
   runtime's limits, so needs that were impossible to express are absent from
   it. Those have to be listed by hand and judged explicitly.
5. **Price every addition.** A surface costs lifetime handling, a Windows export,
   a misuse mode and maintenance; it earns its place only by removing a class of
   workaround.

## The three classes

| Class | Test | What it means for the API |
| --- | --- | --- |
| **Product** | Would the behaviour exist if the host were perfect? | Its needs are candidates for the API. |
| **Host compensation** | Does the component exist only because the host lacks something? | Points at a host gap. Fix the host, or record the limitation — do not turn the workaround into a contract. |
| **Environment shell** | Is it about paths, packaging, logging or the Lua GC rather than input? | Not a component. Needs nothing. |

## Classification

57 components across the three corpora. Counts here are what the scripts
register, not how many files each project has.

| Corpus | Components | Product | Host compensation | Environment shell |
| --- | --- | --- | --- | --- |
| rime-ice | 23 | 17 | 3 | 3 |
| sbsrf | 15 | 13 | 2 | 0 |
| Wanxiang | 19 | 17 | 2 | 0 |
| **Total** | **57** | **47** | **7** | **3** |

Host compensation, all seven:

| Component | What the host is missing | Verdict |
| --- | --- | --- |
| `cold_word_drop` filter + processor | no way to delete or suppress a dictionary entry, so it hides candidates and keeps its own list in a file | **Portable.** A filter that yields nothing is suppression; `std` is the store. Tested in `test/spec_test.cc`. |
| `is_in_user_dict` | no "learned" flag on a candidate, so it reads `type` (`user_table`, `user_phrase`) | **Portable.** `type` carries the answer. Fragile only if a dictionary renames its types. |
| sbsrf `ascii_composer` | no way to observe or override the composition mode, so it constructs the built-in processor and delegates to it | **Out of scope.** Constructing a component means handing the script the engine. |
| sbsrf `selector` | stock `selector` cannot condition on the input, so it constructs one and swaps the select keys around each call | **Out of scope**, same reason. |
| sbsrf `popping` | stock `speller` cannot be told to pop the segment, so it constructs one | **Out of scope**, same reason. |
| sbsrf `key_binder`, Wanxiang `key_binder` | stock `key_binder` matches literal key codes, not a regular expression over the input; both reimplement it | **Portable.** The condition is a processor's job and the actions are `processKey` plus `setOption`; the pilot in `test/spec_test.cc` runs one. |
| Wanxiang `custom_phrase` | no way to build a translator over a dictionary from a script, so it constructs a `script_translator` | **Out of scope.** Same rule as the processors. |

Four components moved class on review. `is_in_user_dict` first looked like a
compensation for a missing flag, but `type` already answers the question. Both
`key_binder`s looked like they needed a new object, and needed a path fix and
nothing else. `editor` and `sp_editor` looked blocked on a confirmed position,
and need a writable segment status; the position itself is rime's exported
`GetConfirmedPosition`.

And the first pass counted nine host compensations per corpus by counting
*files* that touched a missing capability; measured per registered component the
real figure is seven. That correction is the point of doing this on
specifications rather than on grep hits.

Environment shell: rime-ice `cold_word_drop_logger`, `debuger`, `force_gc`.
None is in the input pipeline; `force_gc` cannot exist in JavaScript and is not
needed, since collection is not the script's business.

## Twelve specifications

Compact form. `Observes` is what it reads, `Decides` the rule, `Emits` the
change, `Keeps` what survives a round.

**`autocap_filter` (rime-ice, product).**
Observes the typed input and each candidate's text. Decides: two capitals at the
start mean shout, one means title, anything else leaves the text alone; a
candidate containing a space, non-ASCII, or a text that does not match the code
is left alone. Emits text with the case applied. Keeps nothing.
*Needs:* `with({text})`. *Was:* rebuilt the candidate, losing its span.

**`corrector` (rime-ice, product).**
Observes each candidate's displayed reading (`［gei yu］`) and its text. Decides:
if the reading is in a correction table and the table's text matches, show the
table's reading; otherwise show the original reading, or nothing when
`translator/keep_comments` is off. Emits a comment. Keeps the table.
*Needs:* `with({comment})`. *Host gap:* the reading is only reachable as a
**display string**, because a candidate's spelling is not exposed. Scraping it is
fragile but there is no better answer short of exposing dictionary entries.
*Was:* wrote through `get_genuine()` into the shared candidate.

**`en_spacer` (rime-ice, product).**
Observes the last committed text and each candidate. Decides: if both are words,
the candidate gets a leading space. Emits text. Keeps nothing.
*Needs:* `commitHistory`, `with({text})`.

**`long_word_filter` (rime-ice, product).**
Observes candidate texts and their order. Decides: keep the first `idx-1` in
place, promote up to `count` words longer than the first into position `idx`,
leave the rest in order. Emits a permutation. Keeps nothing.
*Needs:* a translation that can be read ahead. No ordering primitive: the
permutation is the script's.

**`pin_cand_filter` (rime-ice, product).**
Observes the input, each candidate's code (`preedit`) and a schema list of
code/text pairs. Decides: a candidate named by the list moves to the front, in
list order; a code written with spaces also matches its short forms unless one
is listed separately; a candidate whose code is the whole input outranks the
pinned ones. Emits a permutation, and marks the pinned ones. Keeps the parsed
list.
*Needs:* `preedit`, `context.input`, `config.get`. *Was:* 396 lines, largely
because it rebuilds candidate objects; the port keeps them.

**`reduce_english_filter` (rime-ice, product).**
Observes the input, each candidate's preedit, text and type. Decides: when the
input is a short English word on the list, hold the English candidates until
`idx` positions have passed, leaving phrases (space in the preedit), candidates
without a letter, and `user_table` candidates alone. Emits a permutation. Keeps
the word set.
*Needs:* `preedit`, `type`. Note the `user_table` test: the same
implementation-detail signal as `is_in_user_dict`.

**`select_character` (rime-ice, product).**
Observes the key, the selected candidate, the commit text, the caret and the
input. Decides: one of two keys takes the first or last character of the
selected candidate, commits it, and re-inputs the rest. Emits a commit plus a new
input. Keeps nothing.
*Needs:* `getSelectedCandidate`, `getCommitText`, `caretPos`, `commitText`,
`clear`, `pushInput`, and the key event.

**`editor` / `sp_editor` (sbsrf, product).**
Observes the input, the confirmed prefix, the caret and the key. Decides: before
the composition is committed, a confirmed segment is put back to `selected` so
rime's own editor still treats it as re-editable; the rest is schema-specific
pinyin arithmetic. Emits a status change and input edits. Keeps the stroke
property.
*Needs:* `segments` with a writable `status`; the accepted prefix is also the
exported `confirmedPos` getter (the `end` of the last segment at or past
`selected`). The two general parts ship as `sample/js/confirmed_prefix.js`, with
the pinyin arithmetic left out because it is scheme-specific; the pilot that
came first is in `test/spec_test.cc`. `reopenPreviousSegment()` turned out to
mean something else — reopening the trailing zero-length segment, not undoing a
confirmation — and the doc now says so.

**`key_binder`, both corpora (product, partly host compensation).**
Observes the incoming key, the input, the schema's `key_binder/bindings` list,
and each candidate's highlight. Decides: a binding whose `accept` key matches
and whose `match` pattern matches the input fires its actions, in order; the
actions are key sequences fed back to the engine and option changes that keep
the highlighted candidate. Emits the engine's answer plus whatever the actions
changed. Keeps the parsed bindings.
*Needs:* `context` reads and writes, `setOption`, `refreshNonConfirmedComposition`,
`highlight`, `engine.processKey`, the `key_binder/bindings` list read as data,
`parseKey` for the `accept` string, and `parseSequence` for `send_sequence`.
Ships as `sample/js/key_binder.js` and is tested in `test/sample_test.cc`; the
pilot that came first is in `test/spec_test.cc` and also found that v2 spelled a
list index `0` where rime spells it `@0`, so only `get()` worked and the typed
getters did not.
*Not needed:* the stock `key_binder` can already bind a literal key to a
sequence; what it cannot do is condition on the input. That condition is a
processor's work, which is what both scripts already are.

**`cold_word_drop` (rime-ice, host compensation).**
Observes the input, each candidate's code and text, and a key. Decides: hide any
candidate whose (code, text) pair is marked; a key marks the selected one and
saves. Emits a filtered translation, and one mark. Keeps the mark list **on
disk**, because it must outlive the process.
*Needs:* `std.open`, `JSON`, `getSelectedCandidate`. Verified in
`test/spec_test.cc`; the original's Lua-source-as-database becomes JSON, and
nothing else changes.

**`postpone` (sbsrf, product).**
Observes the caret, the option, the segment, and each candidate's text and type.
Decides: only at the end of the input and while the option is on; remember the
first candidate at each code length, and when a remembered word reappears at a
longer length, put it behind the new first, longest-known first; hint candidates
are advice and are left in place. Emits a permutation. Keeps the table per
component.
*Needs:* per-component state, which the factory closure gives.

**`editor` / `sp_editor` (sbsrf, product).**
Observes the confirmed position, the input and key bindings. Decides whether to
reopen a confirmed segment for a correction. Emits input edits.
*Needs:* `context.confirmedPos`, the `end` of the last segment whose `status`
is `selected` or later. It is rime's exported `GetConfirmedPosition`, so no
arithmetic is needed.

**`super_filter` (Wanxiang, product).**
Observes each candidate's type and comment, and its "genuine" values. Decides
which symbol prefixes the comment, and rewrites the comment. Emits a comment.
*Needs:* the type behind a relabel, which `source` gives, and the comment as a
previous filter left it. It reads the genuine type to tell a learned word from a
completion once `simplifier` has run, and that part ports. Its other use,
rewriting the dictionary's own comment past an earlier filter, does not: the
schema's filter order decides that, and the component was written against one
particular order.

**`partial_commit` (Wanxiang, product).**
Observes the composition's spans, the caret and the selection. Decides which
part of the composition to commit and which to keep. Emits a commit and input
edits.
*Blocked:* `composition:spans()` is not in core librime — it is an addition of
the Lua plugin's own C++ side, and does not exist in the library this plugin
links against. At segment boundaries the same cut is expressible with
`segments` and `input.slice`; inside a segment it is not. Recorded as a
limitation rather than worked around.

## The three pilots

`test/spec_test.cc` holds minimal implementations of the three specifications
most likely to strain the contract. All three pass with **no API addition**:

| Pilot | Pressure it puts on the API | Result |
| --- | --- | --- |
| A correction table rewrites a reading | needs to change display only, keep identity | `with({comment})` is enough; no `get_genuine`-style write-through |
| Promotion into a fixed position | needs lookahead and a permutation | generator plus buffers is enough; no ordering primitive |
| Hide a marked word, across restarts | needs suppression and persistence | `yield` nothing suppresses; `std` plus `JSON` persists; no store or delete API |

The third pilot is the interesting one: `cold_word_drop` looked like the clearest
case for a host-level "delete candidate" capability, and it is not. The
capability the component actually needed was a place to put its own data.

## Censored cases

Needs the corpus cannot show, because they were not expressible. Each one has to
be answered explicitly.

| Case | Verdict |
| --- | --- |
| Say what a candidate *is* beyond `type` (dictionary entry, syllables) | **No.** It means exposing dictionary entries; `corrector` will keep scraping the comment. |
| See past an earlier filter's rewrite | **No.** The one fact core itself asks for is the type, and `source` gives it. Text and comment of the shadowed candidate are ordering fragility; composing is the better rule. |
| Suppress or delete a dictionary entry | **No in v2.** Hiding at the filter is enough for the product; real deletion is a dictionary operation, not a display one. |
| Per-candidate cancellation of learning | **No.** Needs the dictionary layer. |
| Declarative ordering of the menu | **No.** Four components reorder; each does it differently and each is short. A shared helper belongs in a JS library, not in the host. |
| Fail loudly instead of silently | **Already there.** A thrown error stops the round and is logged with the script stack. |
| Async or debounced work | **No.** A translator's answer is synchronous by construction. |

## What this changes

- **One addition**: a read-only `source` on the candidate view, holding the type
  it was produced with. `type` stays overridable, because the host relabels it
  itself: `simplifier` wraps candidates as type `simplified`, and core recovers
  the label by unwrapping in `speller` and `single_char_filter`. Freezing `type`
  would forbid what a built-in gear does; providing the relabel without
  `source` would leave any filter placed after `simplifier` unable to recognise
  a learned word. Only the type is exposed this way: core never asks a shadow
  for text or comment.
- **Nothing else**: the nine host compensations resolve into "out of scope"
  (component construction, dictionary learning, LevelDB, reverse databases) or
  "already portable" (suppression, persistence, `type`), and the three pilots
  needed no new surface.
- **Recorded limitations** live in `doc/api-decisions.md` with the recipe for
  each, so the next person does not rediscover them.

## Where this leaves the surface

Five pilots now cover the component shapes that put pressure on the contract:
a correction table, a promotion, hide-with-persistence, a schema key binding and
a re-editable confirmed segment. Together they needed one path fix (a list index
is spelled `@0`), one read (a candidate's `source` type), one getter
(`confirmedPos`, which is rime's exported `GetConfirmedPosition`), and two
functions (`parseKey` and `parseSequence`, so a schema's `accept` and
`send_sequence` can be read without copies of rime's key table and parser). The
key binding also exposed a map that a shared rime does not export an iterator
for, so `config.get()` reads maps through the C API instead. Two of the five —
the key binding and the confirmed prefix — now ship as
`sample/js/key_binder.js` and `sample/js/confirmed_prefix.js`; the other three
are in `sample/js/` or `test/spec_test.cc`.

Everything left needs one of: constructing a built-in component, dictionary
learning, LevelDB, a reverse-lookup database, or `composition:spans()`. These are
permanent "no" for v2, recorded with their reasons in `doc/api-decisions.md`, not
backlog items. Two schema-level observations are worth keeping in mind but are
not API work: a *built-in* `key_binder` binding cannot be conditioned on the
input, so that needs a processor; and a filter cannot see past another filter by
design, so the schema's filter order is the tool.
