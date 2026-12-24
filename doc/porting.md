# Porting existing components

The v2 API was built by porting Lua scripts from rime-ice, sbsrf and Wanxiang,
and adding what they needed. That proves the API is **sufficient** — the scripts
run — but not that it is **necessary**: a script may be working around a host
limitation, or around a flaw in its own design, and copying it would make the
flaw part of the contract.

This page checks both directions. It records what the ports needed, which
additions passed the design rules, and why the rest stay out. The complete ports
and their tests live in `lua-ports/` beside the corpora; this repository keeps
one representative sample per capability. The rules that decide an addition are
in [`design.md`](design.md).

## Porting one component

1. Read the Lua and write the specification: what it observes, decides, emits,
   and keeps between rounds. That list, not the Lua structure, is the input.
2. Match each need to a member in [`js-api.md`](js-api.md). If it needs a raw
   database, `eval`, config writing, dictionary entries or async handlers,
   check [`design.md`](design.md) before working around it.
3. Write the JavaScript against the test host and add a case in
   `test/js/samples.test.js`; see [`testing.md`](testing.md).
4. Add a C++ test only when the behaviour needs a real dictionary, deployment
   or key routing.
5. Compare behaviour with the original. Record a deliberate difference in the
   header or the table below.
6. Update `sample/README.md` and this page's corpus table.

## Method

1. **Write the specification, not the implementation.** For each component:
   what it observes, decides, emits, keeps between rounds, and what happens when
   it fails. `postpone`'s specification is "a word already offered first at a
   shorter code does not come before the new first candidate", not "a map from
   code length to word".
2. **Classify the component.** Only one class can justify new API.
3. **Write a minimal implementation from the specification, without reading the
   Lua.** The differences then measure over-fitting: what the port needed beyond
   the specification, and what the specification needed beyond the API.
4. **Add the censored cases.** A corpus contains what its authors could express
   under their runtime's limits; impossible needs are absent and must be listed
   by hand.
5. **Price every addition.** A surface costs lifetime handling, a Windows
   export, a misuse mode and maintenance. It earns its place only by removing a
   class of workaround.

## Status

The three corpora register 57 components: 47 product components, 7 that work
around a host gap, and 3 that are packaging or logging. Ports are per registered
component, not per file — one file can register as several gears by branching on
`kind`. Lua role suffixes (`*T`, `*F`, `*P`) are not part of the JavaScript
contract; drop them from the prescription.

| Corpus | Representative sample here | Full ports in `lua-ports/` | Left out |
| --- | --- | --- | --- |
| rime-ice | date, number and calculator translators; autocap, spacer, corrector, reducer, t9, uuid and selection filters; lunar | the same components against real dictionaries and reverse databases | `force_gc` (packaging) |
| sbsrf | number and datetime helpers, select-key comments | datetime, number and select-key; postpone, stroke, radical, emoji, fixed-phrase and stroke-lookup filters; the two back-fill processors; key binder; hint; auto_length; selector, ascii_composer and popping | `utils/calculator` (`eval`) |
| Wanxiang | number, random, Unicode and English-case samples | number conversion, random tools, Unicode, key binder, scheme switcher, candidate and charset filters, symbol tables, super_english, custom_phrase, super_comment_preedit, auto_phrase, context_reorder, input_statistics, super_sequence, unicode_conversion | two syllable-bound ported, two `super_` scripts analyzed and partly extracted, two build-time tables, three port decisions (below) |

Porting is closed at this point. What remains is not an unfinished backlog: each
entry below has a reason that will not change by writing more JavaScript.

Wanxiang's `super_processor` and `super_lookup` were analyzed rather than ported.
Both are built around one schema: a mobile keyboard, a fixed double-pinyin
table, tone digits and a specific spelling algebra. Only the part that does not
depend on that schema was taken.

| Script | What was taken | What stays with the schema |
| --- | --- | --- |
| `super_processor` | the keypad map, the page arithmetic and the menu guard: `sample/js/numpad_select.js` | letter selection duplicates `key_binder`; quick symbols, the repeat and backspace limits, and the even-code aux boundary encode Wanxiang's mobile and double-pinyin rules |
| `super_lookup` | the shape of the problem: split the input on `composition.syllables`, then match a candidate's reverse code, as `force_upper_aux` does for its lock | tone digits, `charset_filter`, the `speller/algebra` projections and the correction scan assume Wanxiang's schema and data; a sample would be a Wanxiang emulator, not a demonstration |

## rime-frost

The reference is `gaboolic/rime-frost` master, a Lua schema. Its
auxiliary-code filter is `lua/aux_lookup_filter.lua`, which reads a
`char=code` table and also registers a character-by-character processor; the
older `lua/search.lua` reaches the dictionary through `Memory` and
`ReverseLookup`. The rest of its components overlap with the samples already
ported from the Lua corpora.

`HuangJian/rime-frost@hj/js` (commit `67409d5`) is a qjs port of the same
schema. It registers 20 components in `rime_frost.custom.yaml`: 4 processors,
10 filters and 7 translators, with `shortcut` in two roles. Because it was
written for qjs, it checks the surface without a translation step. It also
adds `en2cn`, `cn2en_pinyin` and a code→word `search.filter`; those are qjs
additions or rewrites, not the original's shape.

| Group | Components | Result |
| --- | --- | --- |
| Both | `autocap_filter`, `calculator`, `date_translator`, `is_in_user_dict`, `long_word_filter`, `lunar_translator`, `number_translator`, `pin_cand_filter`, `reduce_english_filter`, `select_character`, `unicode_translator` | `sample/js/` and their tests |
| Original aux lookup | `aux_lookup_filter.lua`, `search.lua` | `sample/js/aux_lookup_filter.js` ports the filter half; `search.lua` maps to `dictionary()` and `reverse()` |
| qjs additions | `en2cn`, `cn2en_pinyin` | not ported; they are not the original's shape |
| qjs rewrites | `search.filter`, `charset_filter`, `help_menu`, `pairs`, `shortcut`, `slash`, `sort_by_pinyin` | `pairs.js` and `sort_by_pinyin.js` ship; the other five are not ported |
| Not a component | `benchmark.filter`, `bundle.js` | diagnostic and build tooling |

The qjs rewrites stay inside the surface. `pairs` and `shortcut` use
`std`/`os` for a process and the platform; `slash` replaces
`segment.candidateSize` with `getCandidateAt(i + 1)`; `help_menu` can show
`rime.version` and `rime.distribution`, and qjs's memory line is cosmetic. The
shape differences are mechanical: a qjs class with `constructor(env)` and
`finalizer()` becomes `create({...})` and `dispose()`, `new Candidate(...)`
becomes a plain object or `with({...})`, and a mutable candidate becomes
`with()`. One difference is a trap: a qjs generator may `return iter` to pass
the upstream remainder through, while here a generator must `yield*` it, or the
rest of the menu is dropped. The corpus also uses an npm package
(`lunar-typescript`) and qjs's bundled output; this loader has no bare
`node_modules` resolution, so a port vendors or bundles the dependency. That is
an authoring step, not a host capability.

### The auxiliary-code table

The original aux filter reads `lua/aux_code/moqi_aux_code.txt`: 40,502
`char=code` rows, about 298 KiB, loaded lazily into a Lua table. A candidate
matches when one of its characters has a code starting with the typed aux; a
two-letter aux may also match a subsequence across characters.
`sample/js/aux_lookup_filter.js` ports the filter and reads the same text file
lazily with `std.loadFile`, so a normal composition never loads it. On load it
builds a sorted code-point index in typed arrays plus one packed string, which
keeps the 40,502-row table near 2 MB resident rather than the ~15 MB a `Map` of
code arrays needs. The original's `char_processor` and its select-time input
cleanup are not ported, so the sample covers phrases and sentences, while
`table_translator@frost_aux` keeps the single-character path.

The older `search.lua` uses rime's `Memory` and `ReverseLookup`; that path is
`dictionary()` and `reverse()`.

The qjs branch also adds `en2cn` and `cn2en_pinyin`, and rewrites
`search.filter` as a code→word prefix table. They are not the original's
Chinese↔English feature, which is the `chinese_english` OpenCC simplifier
(`opencc/chinese_english.txt`, `opencc/english_chinese.txt`) plus the
`en`/`cn_en` dictionaries. They are not ported here.

The table is static schema data: shipped with the schema, identical for every
user, and never written at runtime. It is not a user dictionary and not a
component store.

The user dictionary is not an option for static data. Writing it through
`userDictionary()` would duplicate shared data per user, write it on first run,
put it into backup and sync, and mix it with learned words. `store` is not an
option either: it is an eager file-backed map for small component state.
`LevelDb` is `UserDb`'s backend, not a general key-value store; it carries
metadata, recovery and transactions for learning, has no `RIME_DLL`, and stays
unexposed. The API stops at `dictionary()`, `reverse()`, `userDictionary()` and
`store()`; a general read-only table is not one of them.

`SampleTest.AuxLookupFilter` runs the text-map path.

The three data classes and the rule behind this decision are in
[`design.md`](design.md#data-and-lifetime).

## Shared capabilities

This is the capability view of the ports. A new port can be checked against a
row instead of re-reading a corpus.

| Capability | rime-ice | sbsrf | Wanxiang | v2 surface |
| --- | --- | --- | --- | --- |
| Read the input, caret, preedit, selected candidate, commit text | yes | yes | yes | `context` reads, `getPreedit`, `getCandidatePreview` |
| Walk segments and read the composition | occasional | yes | yes | `context.segment`, `context.segments`, `context.composition` |
| Rewrite a candidate's text, comment or preedit | yes | yes | yes | `candidate.with({ text, comment, preedit })` |
| Reorder or suppress candidates while reading ahead | yes | yes | yes | the filter's forward-only translation argument |
| Read nested schema config | yes | yes | yes | `config.get(path)` and typed getters |
| Keep state between rounds | yes | yes | yes | the `create()` closure |
| Share state between components of one engine | pilot | no | yes | `engine.shared` |
| Persist small records across processes | cold-word list | file-backed tables | learned records | `store`, `std` |
| Static dictionary and reverse lookup | search | lookup filters | many | `dictionary(name)`, `dictionary(engine, { namespace })`, `reverse`, `reverseFile` |
| User-dictionary lookup and learning | search | no | yes | `userDictionary(name)`, `userDictionary(engine, { namespace })` |
| Read every segment's selected candidate | no | no | yes | `segment.selectedCandidate`, `segment.getCandidateAt` |
| Parse a schema key or `send_sequence` | key binder | key binder | key binder | `parseKey`, `parseSequence` |
| Observe rime events, switch schema, feed a key | yes | no | yes | `context.on`, `engine.applySchema`, `engine.processKey` |
| Wrap a built-in gear | no | ascii_composer, selector, popping | custom_phrase, super_english, super_lookup | `engine.processor(name, { namespace })`, `engine.translator(name, { namespace })` |
| Read syllable boundaries | no | no | four components | `candidate.syllables`, `composition.syllables` |
| Build a candidate from a dictionary entry | no | no | no | **out**: no dictionary-entry type |

## What remains

| Component | Needs | Why it stays out |
| --- | --- | --- |
| Wanxiang `super_tips` | compile text files into a tips table, then follow the selection | build-time data; `store` is for small records |
| Wanxiang `super_replacer` | compile 1730 lines of replacement tables | same, at a larger size |
| Wanxiang `super_calculator` | evaluate a Lua-like expression | would be a parser, not a host capability |
| Wanxiang `shijian` | emit festival data from context and config | deferred data; port when a schema needs it |
| Wanxiang `version_display` | print the project version | packaging, not a component |
| sbsrf `utils/calculator` | evaluate a Lua expression with a function library | `eval`; the rime-ice calculator parses instead |
| rime-ice `force_gc` | collect garbage explicitly | JavaScript owns its heap |

## Syllable boundaries

A phrase knows where its syllables split in the input. Rime keeps that in
`Spans` vertices produced by a `PhraseSyllabifier`; the script translator
reconstructs them from the syllable graph, the table translator from word
lengths. The Lua plugin exposes the result through `Segment:spans()` and
`Composition:spans()`.

The host-side gap was the vertices. `Spans::vertices()` now returns them, so a
binding does what librime-lua does:

```cpp
const an<Candidate> genuine = Candidate::GetGenuineCandidate(candidate);
const auto vertices = As<Phrase>(genuine)
                          ? As<Phrase>(genuine)->spans().vertices()
                          : vector<size_t>{genuine->start(), genuine->end()};
```

`Phrase::spans()` and `Spans::vertices()` are header-inline, so no new exported
symbol is needed; the only symbol is the already-exported
`Candidate::GetGenuineCandidate`. `src/compat/spans.cc` keeps the gear header
out of the bindings and returns the one span of a candidate that is not a
`Phrase`.

The plugin converts the byte offsets to JavaScript indices with the same helper
it uses for candidate and segment ranges, and exposes:

```
candidate.syllables      -> Array<{ start, end }> | null
composition.syllables    -> Array<{ start, end }>
```

Ranges are half-open, in order, and cover the candidate. `composition.syllables`
is the union of the selected candidates' ranges plus the segment bounds. Both
are copies; a script never holds a `Spans` or a `Phrase`.

Rejected alternatives: expose `Spans` or `Phrase`; rebuild `ScriptSyllabifier`
from the exported `Prism` and `Syllabifier`, which duplicates rime's DFS and
correction rules; add a `RIME_DLL` free function, which became unnecessary once
`Spans::vertices()` existed and the inline path passed the Windows symbol
guard.

## Port decisions

These are decisions, not gaps. No host API can remove them.

| Decision | Components | Position |
| --- | --- | --- |
| `eval` is a language feature, not a host capability | `utils/calculator`, `super_calculator` | write a parser, port a restricted grammar, or leave out; do not add `load()` |
| A raw persistent database is not a capability | LevelDb consumers | use `store` for small component state and the schema's `dictionary`/`reverse` for static data, or leave out |
| A raw dictionary object is not a capability | `Memory` consumers | use the namespace lexicon (`dictionary`/`userDictionary` with the schema's `prism`, `packs`, `user_dict`, `db_class`), not `Memory` |
| Large static data is a port | `shijian` | defer until a schema needs it |
| Packaging is not a component | `force_gc`, `version_display` | no API |

## Three kinds of component

| Kind | Test | What it means |
| --- | --- | --- |
| Product | Would the behaviour exist if the host were perfect? | Its needs are candidates for the API. |
| Works around a host gap | Does the component exist only because the host lacks something? | Fix the host, or record the limitation; do not turn the workaround into a contract. |
| Packaging or logging | Is it about paths, packaging, logging or the Lua GC rather than input? | Not a component; needs nothing. |

Host gaps found in the corpus, and the components that work around them:

| Component | What the host is missing | Verdict |
| --- | --- | --- |
| `cold_word_drop` filter and processor | no way to delete or suppress a dictionary entry, so it hides candidates and keeps its own list in a file | **Portable.** Yielding nothing suppresses; `store` keeps the mark list. Ships as `sample/js/cold_word_drop.js`. |
| `is_in_user_dict` | no "learned" flag on a candidate, so it reads `type` (`user_table`, `user_phrase`) | **Portable.** `type` carries the answer. Fragile only if a dictionary renames its types. |
| sbsrf `ascii_composer` | no way to observe or override the composition mode, so it constructs the built-in processor and delegates to it | **Ported through a proxy.** `engine.processor("ascii_composer", …)` constructs the gear without handing the script the engine. |
| sbsrf `selector` | stock `selector` cannot condition on the input, so it constructs one and swaps the select keys around each call | **Ported through a proxy**, same shape; `schema.selectKeys` is writable. |
| sbsrf `popping` | stock `speller` cannot be told to pop the segment, so it constructs one | **Ported through a proxy**, same shape. |
| sbsrf `key_binder`, Wanxiang `key_binder` | stock `key_binder` matches literal key codes, not a regular expression over the input; both reimplement it | **Portable.** The condition belongs to a processor; the actions are `processKey` and `setOption`. The pilot in `test/spec_test.cc` runs one. |
| Wanxiang `custom_phrase` | no way to build a translator over a dictionary from a script, so it constructs a `script_translator` | **Ported through a proxy.** `engine.translator("script_translator", { namespace })` returns native candidates. |

Some components changed class on review. `is_in_user_dict` first looked like a
workaround for a missing flag, but `type` already answers the question. Both
`key_binder`s looked like they needed a new object and needed a path fix and
nothing else. `editor` and `sp_editor` looked blocked on a confirmed position,
but the position is rime's exported `GetConfirmedPosition`; what they need is a
writable segment status.

An earlier pass counted nine workarounds in total by counting *files* that
touched a missing capability. Measured per registered component the figure is
seven. That correction is the reason for working from specifications rather
than search hits.

## Thirteen specifications

Compact form. `Observes` is what the component reads, `Decides` the rule,
`Emits` the change, `Keeps` what survives a round. Some entries cover a pair of
related components.

**`autocap_filter` (rime-ice, product).**
Observes the typed input and each candidate's text. Decides: two capitals at
the start mean shout, one means title, anything else leaves the text alone; a
candidate containing a space, non-ASCII, or a text that does not match the code
is left alone. Emits text with the case applied. Keeps nothing.
*Needs:* `with({text})`. *Was:* rebuilt the candidate, losing its span.

**`corrector` (rime-ice, product).**
Observes each candidate's displayed reading (`［gei yu］`) and its text. Decides:
if the reading is in a correction table and the table's text matches, show the
table's reading; otherwise show the original reading, or nothing when
`translator/keep_comments` is off. Emits a comment. Keeps the table.
*Needs:* `with({comment})`. *Host gap:* the reading is reachable only as a
display string, because a candidate's spelling is not exposed. Scraping it is
fragile, but there is no better answer short of exposing dictionary entries.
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
is listed separately; a candidate whose code is the whole input comes out
rather than being held back. Emits a permutation, and marks the pinned ones.
Keeps the parsed list.
*Needs:* `preedit`, `context.input`, `config.get`. *Was:* 396 lines, largely
because it rebuilt candidate objects; the port keeps them.

**`reduce_english_filter` (rime-ice, product).**
Observes the input, each candidate's preedit, text and type. Decides: when the
input is a short English word on the list, hold the English candidates until
`idx` positions have passed, leaving phrases (space in the preedit), candidates
without a letter, and `user_table` candidates alone. Emits a permutation. Keeps
the word set.
*Needs:* `preedit`, `type`. The `user_table` test is the same
implementation-detail signal as `is_in_user_dict`.

**`select_character` (rime-ice, product).**
Observes the key, the selected candidate, the commit text, the caret and the
input. Decides: one of two keys takes the first or last character of the
selected candidate, commits it, and re-inputs the rest. Emits a commit plus a
new input. Keeps nothing.
*Needs:* `getSelectedCandidate`, `getCommitText`, `caretPos`, `commitText`,
`clear`, `pushInput`, and the key event.

**`editor` / `sp_editor` (sbsrf, product).**
Observes the input, the confirmed prefix, the caret, the key and the schema's
key bindings. Decides: before the composition is committed, a confirmed segment
is put back to `selected` so rime's own editor still treats it as re-editable;
the rest is schema-specific pinyin arithmetic. Emits a status change and input
edits. Keeps the stroke property.
*Needs:* `segments` with a writable `status`, and `context.confirmedPos` (rime's
exported `GetConfirmedPosition`, the end of the last segment at or past
`selected`). The two general parts ship as `sample/js/confirmed_prefix.js`,
with the pinyin arithmetic left out because it is scheme-specific; the pilot is
in `test/spec_test.cc`. `reopenPreviousSegment()` turned out to mean something
else — reopening the trailing zero-length segment, not undoing a confirmation.

**`key_binder`, both corpora (product, partly a workaround).**
Observes the incoming key, the input, the schema's `key_binder/bindings` list,
and each candidate's highlight. Decides: a binding whose `accept` key matches
and whose `match` pattern matches the input fires its actions, in order. The
actions are key sequences fed back to the engine and option changes that keep
the highlighted candidate. Emits the engine's answer plus whatever the actions
changed. Keeps the parsed bindings.
*Needs:* `context` reads and writes, `setOption`,
`refreshNonConfirmedComposition`, `highlight`, `engine.processKey`, the
`key_binder/bindings` list read as data, `parseKey` for the `accept` string, and
`parseSequence` for `send_sequence`. Ships as `sample/js/key_binder.js` and is
tested in `test/sample_test.cc`; the pilot is in `test/spec_test.cc`. The pilot
also found that the API spelled a list index `0` where rime spells it `@0`, so
only `get()` worked and the typed getters did not.
*Not needed:* the stock `key_binder` can already bind a literal key to a
sequence; what it cannot do is condition on the input. That condition is a
processor's work, which is what both scripts already are.

**`cold_word_drop` (rime-ice, works around a host gap).**
Observes the input, each candidate's code and text, and a key. Decides: hide
any candidate whose (code, text) pair is marked; a key marks the selected one
and saves. Emits a filtered translation and one mark. Keeps the mark list **on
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

**`super_filter` (Wanxiang, product).**
Observes each candidate's type and comment, and its "genuine" values. Decides
which symbol prefixes the comment, and rewrites the comment. Emits a comment.
*Needs:* the type behind a relabel, which `source` gives, and the comment as a
previous filter left it. It reads the genuine type to tell a learned word from
a completion once `simplifier` has run. The port writes the visible comment
with `candidate.with({ comment })`; the original mutated the genuine candidate,
which only works while the filter order leaves that object visible.

**`partial_commit` (Wanxiang, product).**
Observes the composition's spans, the caret and the selection. Decides which
part of the composition to commit and which to keep. Emits a commit and input
edits. Keeps no state.
*Needs:* `composition.syllables` for the cut, the caret, the selection, and
`commitText`/`clear`/`pushInput` from a processor. Ships as
`sample/js/partial_commit.js`; the original's `[`/`]` half is
`sample/js/select_character.js`.

**`force_upper_aux` (Wanxiang, product).**
Observes the input, the composition's spans, the selected candidate and a key.
Decides how many syllables to lock with the candidate's auxiliary codes: the
first press locks all of them, the next one drops the last, and BackSpace
unlocks. Emits an input rewrite. Remembers the first candidate seen at each
syllable count, because the shorter lock starts from that word.
*Needs:* `composition.syllables` for the pieces, `reverse()` for the codes,
the update event for the memory, and `setInput` from a processor. Ships as
`sample/js/force_upper_aux.js`; Wanxiang's `is_special_mode` becomes a tag test
on the back segment.

## Pilots

`test/spec_test.cc` holds minimal implementations written from specifications.
All five pass. The first three needed no new surface; the last two needed the
functions and getter named in their rows.

| Pilot | Pressure it puts on the API | Result |
| --- | --- | --- |
| A correction table rewrites a reading | change display only, keep identity | `with({comment})` is enough; no `get_genuine`-style write-through |
| Promotion into a fixed position | lookahead and a permutation | a generator plus buffers is enough; no ordering primitive |
| Hide a marked word, across restarts | suppression and persistence | yielding nothing suppresses; `std` plus `JSON` persists (the port uses `store`); no delete API |
| Route a schema binding to a key sequence | condition on the input, parse rime's key syntax | `parseKey`, `parseSequence`, `engine.processKey`, and a map read |
| Make a confirmed segment editable again | find the accepted prefix, write a segment status | `confirmedPos` and `setStatus` |

The third pilot is the interesting one: `cold_word_drop` looked like the
clearest case for a host-level "delete candidate" capability, and it is not. The
capability the component actually needed was a place to put its own data.

Together the five settled one path fix (a list index is spelled `@0`), one read
(a candidate's `source` type), one getter (`confirmedPos`), two functions
(`parseKey` and `parseSequence`), and a way to read a map (`config.get()`).
The key binding and the confirmed prefix now ship as
`sample/js/key_binder.js` and `sample/js/confirmed_prefix.js`; the other three
are in `sample/js/` or `test/spec_test.cc`.

## Needs the corpus cannot show

These were impossible to express in the source runtimes, so no script shows
them. Each was judged explicitly.

| Case | Verdict |
| --- | --- |
| Say what a candidate *is* beyond `type` (dictionary entry, syllables) | **No** for dictionary entries: it means exposing them, so `corrector` keeps scraping the comment. Syllables are `candidate.syllables` and `composition.syllables` (see above). |
| See past an earlier filter's rewrite | **No.** The one fact core itself asks for is the type, and `source` gives it. Text and comment of the shadowed candidate are ordering fragility; composing is the better rule. |
| Suppress or delete a dictionary entry | **No.** Hiding at the filter is enough for the product; real deletion is a dictionary operation, not a display one. |
| Per-candidate cancellation of learning | **No.** Needs the dictionary layer. |
| Declarative ordering of the menu | **No.** Four components reorder, each differently and each briefly. A shared helper belongs in a JavaScript library, not in the host. |
| Fail loudly instead of silently | **Already there.** A thrown error stops the round and is logged with the script stack. |
| Async or debounced work | **No.** A translator's answer is synchronous by construction. |

## What this leaves

The review itself added one read: `source`, the type a candidate was produced
with, which lets a filter placed after `simplifier` still recognise a learned
word. The ports added the namespace lexicon, `segment.selectedCandidate`, the
shared `store` and the two gear proxies; each is covered by a real component
and its tests.

Everything else resolved into "out of scope" (a raw database or dictionary,
`eval`, `Spans` objects) or "already portable" (suppression, persistence,
`type`, key parsing, map reads, explicit user dictionary writes). Framework
composition is now a supported addition, shaped as two typed proxies rather
than a generic `component(kind, name)`; the processor and translator forms are
pinned in `test/gear_api_test.cc`, and the Windows DLL check is still pending.

Two observations are worth keeping in mind but are not API work: a built-in
`key_binder` binding cannot be conditioned on the input, so that needs a
processor; and a filter cannot see past another filter by design, so the
schema's filter order is the tool.