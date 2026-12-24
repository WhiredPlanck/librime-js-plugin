# Porting existing components

English | [简体中文](porting.zh-CN.md)

API v2 was shaped by porting Lua components from rime-ice, sbsrf and Wanxiang.
That proves the API is sufficient to run them; it does not prove every
workaround or design choice in those scripts belongs in the contract. Some
components work around a missing host capability, and others carry their own
structural problems.

Porting starts from behaviour, not from the source structure. Full ports and
tests live in `lua-ports/` beside the corpora; this repository keeps one
representative sample per capability. The rules for adding API are in
[design notes](design.md).

## Porting flow

1. Read the original and write a behaviour spec: what it observes, decides,
   emits, keeps between rounds, and does when it fails.
2. Match each need to a member in the [JavaScript component API](js-api.md). If
   it seems to need a raw database, `eval`, config persistence, dictionary
   entries or async handlers, check [design notes](design.md) before working
   around it.
3. Write the minimal JavaScript against that spec, using the
   [Node test host](testing.md), and add a case in
   `test/js/samples.test.js`.
4. Add a C++ test only when behaviour depends on a real dictionary, deployment
   or key routing.
5. Compare with the original. Record deliberate differences in the file header
   or the tables below.
6. Update `sample/README.md` and the corpus table in this document.

Write the specification before reading the Lua structure too closely. For
example, `postpone`'s spec is "a word already offered at a shorter code must not
come before a new first candidate", not "a map from code length to word".
Implementing from the spec measures over-fitting: what the port needed beyond
the spec, and what the spec needed beyond the API.

A corpus contains only what its authors could express in their runtime.
Impossible needs are absent and must be listed by hand. Every addition also has
a cost in lifetime handling, Windows exports, misuse modes and maintenance; it
earns its place only by removing a class of workarounds.

## Classify the component

| Kind | Test | What it means for the API |
| --- | --- | --- |
| Product | Would the behaviour exist if the host were perfect? | Its needs are candidates for the API |
| Works around a host gap | Does the component exist only because the host lacks something? | Fix the host or record the limitation; do not turn the workaround into a contract |
| Packaging or logging | Is it about paths, packaging, logging or Lua GC rather than input? | Not a component; needs no API |

Count ports by registered component, not by file. One file can register
several gears by branching on `kind`. Lua role suffixes (`*T`, `*F`, `*P`) are
not part of the JavaScript contract; remove them from the prescription.

## Lua and qjs conversions

qjs class shapes map to the current API as follows:

| qjs | Current API |
| --- | --- |
| `constructor(env)` | `create({...})` |
| `finalizer()` | `dispose()` |
| `new Candidate(...)` | a plain candidate spec, or `candidate.with({...})` |
| a mutable candidate | `with()` |

One generator difference is easy to miss: a qjs generator may use
`return iter` to pass the upstream remainder through. Here it must be:

```js
yield* iter;
```

Without `yield*`, the rest of the menu is dropped.

The loader has no bare `node_modules` resolution. A port that uses an npm
package, such as the qjs corpus's `lunar-typescript`, must vendor or bundle it.
That is an authoring step, not a new host capability.

## What the corpus shows

The three corpora register 57 components: 47 product components, 7 workarounds
for a host gap, and 3 packaging or logging components. Thirty-nine of the 57
can be expressed with this API.

| Corpus | Representative samples here | Full ports in `lua-ports/` | Left out |
| --- | --- | --- | --- |
| rime-ice | date, number and calculator translators; autocap, spacer, corrector, reducer, t9, uuid and selection filters; lunar | the same components against real dictionaries and reverse databases | `force_gc` (packaging) |
| sbsrf | number and datetime helpers, select-key comments | datetime, number and select-key; postpone, stroke, radical, emoji, fixed-phrase and stroke-lookup filters; the two back-fill processors; key binder; hint; auto_length; selector, ascii_composer and popping | `utils/calculator` (`eval`) |
| Wanxiang | number, random, Unicode and English-case samples | number conversion, random tools, Unicode, key binder, scheme switcher, candidate and charset filters, symbol tables, super_english, custom_phrase, super_comment_preedit, auto_phrase, context_reorder, input_statistics, super_sequence, unicode_conversion | two syllable-bound ports; two `super_` scripts analysed and partly extracted; two build-time tables; three port decisions below |

The two Wanxiang `super_` scripts were analysed rather than fully ported.
Both assume a mobile keyboard, a fixed double-pinyin table, tone digits and a
specific spelling algebra. Only the schema-independent parts were taken.

| Script | What was taken | What stays with the schema |
| --- | --- | --- |
| `super_processor` | keypad map, page arithmetic and menu guard: `sample/js/numpad_select.js` | letter selection duplicates `key_binder`; quick symbols, repeat/backspace limits and the even-code auxiliary boundary encode Wanxiang's mobile and double-pinyin rules |
| `super_lookup` | split the input on `composition.syllables`, then match a candidate's reverse code, as `force_upper_aux` does for its lock | tone digits, `charset_filter`, `speller/algebra` projections and the correction scan assume Wanxiang's schema and data; a sample would be a Wanxiang emulator |

### rime-frost

The reference is `gaboolic/rime-frost` master, a Lua schema. Its auxiliary-code
filter is `lua/aux_lookup_filter.lua`, which reads a `char=code` table and also
registers a character-by-character processor. The older `lua/search.lua`
reaches the dictionary through `Memory` and `ReverseLookup`.

`HuangJian/rime-frost@hj/js` (commit `67409d5`) is a qjs port of the same
schema. It registers 20 components in `rime_frost.custom.yaml`: 4 processors,
10 filters and 7 translators, with `shortcut` in two roles.

| Group | Components | Result |
| --- | --- | --- |
| Both | `autocap_filter`, `calculator`, `date_translator`, `is_in_user_dict`, `long_word_filter`, `lunar_translator`, `number_translator`, `pin_cand_filter`, `reduce_english_filter`, `select_character`, `unicode_translator` | `sample/js/` and their tests |
| Original auxiliary lookup | `aux_lookup_filter.lua`, `search.lua` | `sample/js/aux_lookup_filter.js` ports the filter half; `search.lua` maps to `dictionary()` and `reverse()` |
| qjs additions | `en2cn`, `cn2en_pinyin` | not ported; they are not the original's shape |
| qjs rewrites | `search.filter`, `charset_filter`, `help_menu`, `pairs`, `shortcut`, `slash`, `sort_by_pinyin` | `pairs.js` and `sort_by_pinyin.js` ship; the other five are not ported |
| Not a component | `benchmark.filter`, `bundle.js` | diagnostic and build tooling |

The qjs rewrites stay inside the surface. `pairs` and `shortcut` use `std`/`os`
for a process and the platform; `slash` replaces `segment.candidateSize` with
`getCandidateAt(i + 1)`; `help_menu` can show `rime.version` and
`rime.distribution`. The shape changes are mechanical: classes become
`create({...})` and `dispose()`, and candidate mutation becomes `with({...})`.

The original `lua/aux_code/moqi_aux_code.txt` has 40,502 `char=code` rows and
is about `298 KiB`. A candidate matches when one character's code starts with
the typed auxiliary code; a two-letter code may also match a subsequence across
characters.

`sample/js/aux_lookup_filter.js` ports the filter and reads the same file lazily
with `std.loadFile`, so normal composition never loads it. On load it builds a
sorted code-point index in typed arrays plus one packed string, keeping the
40,502-row table near `2 MB` resident instead of about `15 MB` for a `Map` of
code arrays. The original's `char_processor` and select-time input cleanup are
not ported; the sample covers phrases and sentences, while
`table_translator@frost_aux` keeps the single-character path.
`SampleTest.AuxLookupFilter` runs the text-map path.

The qjs branch also adds `en2cn`, `cn2en_pinyin` and a code→word prefix
`search.filter`. Those are not the original Chinese↔English feature, which uses
the `chinese_english` OpenCC simplifier (`opencc/chinese_english.txt`,
`opencc/english_chinese.txt`) plus the `en`/`cn_en` dictionaries. They are not
ported here.

The auxiliary table is static schema data: identical for every user and never
written at runtime. It does not belong in the user dictionary, which would copy
it per user and put it into sync and learning, or in `store`, which is an eager
file-backed map for small component state. `LevelDb` is `UserDb`'s backend, not
a general read-only table. The API stops at `dictionary()`, `reverse()`,
`userDictionary()` and `store()`.

## Capability map

| Capability | rime-ice | sbsrf | Wanxiang | v2 surface |
| --- | --- | --- | --- | --- |
| Read input, caret, preedit, selected candidate, commit text | yes | yes | yes | `context` reads, `getPreedit`, `getCandidatePreview` |
| Walk segments and read the composition | occasional | yes | yes | `context.segment`, `context.segments`, `context.composition` |
| Rewrite candidate text, comment or preedit | yes | yes | yes | `candidate.with({ text, comment, preedit })` |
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

## Port decisions by task

### Rewrite what is displayed, keep identity

- `autocap_filter` observes the typed input and candidate text. Two leading
  capitals mean shout, one means title; candidates containing a space,
  non-ASCII text, or text that does not match the code are left alone. Uses
  `with({text})` instead of rebuilding the candidate.
- `corrector` observes the displayed reading (`［gei yu］`) and text. If the
  reading is in a correction table and the text matches, it shows the table's
  reading; otherwise the original reading, or nothing when
  `translator/keep_comments` is off. Uses `with({comment})`. The reading is only
  reachable as a display string because candidate spelling is not exposed;
  scraping it is fragile but preferable to exposing dictionary entries.
- `en_spacer` reads the last commit and each candidate; if both are words, it
  adds a leading space. Uses `commitHistory` and `with({text})`.
- `super_filter` observes candidate type, comment and genuine values. It uses
  `source` to tell a learned word from a completion after `simplifier` has run,
  and rewrites the visible comment with `candidate.with({ comment })`.

### Reorder and suppress

- `long_word_filter` keeps the first `idx-1` candidates in place, promotes up to
  `count` words longer than the first into position `idx`, and leaves the rest
  in order. A generator and buffers are enough; no ordering primitive is
  needed.
- `pin_cand_filter` uses the input, each candidate's `preedit` and a config list
  of code/text pairs. Listed candidates move to the front in list order; a code
  written with spaces also matches its short forms unless listed separately; a
  candidate whose code is the whole input comes out rather than being held
  back. Marks pinned candidates. The original rebuilt candidate objects in 396
  lines; the port keeps identity.
- `reduce_english_filter` holds English candidates for a listed short English
  word until `idx` positions have passed, leaving phrases, candidates without a
  letter and `user_table` candidates alone. Uses `preedit` and `type`.
- `cold_word_drop` hides any candidate whose `(code, text)` pair is marked; a
  processor marks the selected one and saves the mark list on disk through
  `store`. Suppression is "yield nothing"; real deletion is a dictionary
  operation, not an API requirement. `test/spec_test.cc` covers the offline
  form with `std` and `JSON`.
- `postpone` acts only at the end of the input while its switch is on. It
  remembers the first candidate at each code length and puts a remembered word
  behind a new first candidate at a longer length, longest-known first; hint
  candidates are left in place. State lives in the factory closure.

### Keys and composition edits

- `select_character` takes the first or last character of the selected
  candidate, commits it and re-inputs the rest. Uses `getSelectedCandidate`,
  `getCommitText`, `caretPos`, `commitText`, `clear`, `pushInput` and the key
  event.
- `editor` / `sp_editor` put a confirmed segment back to `selected` before
  commit so Rime's editor treats it as re-editable; the rest is schema-specific
  pinyin arithmetic. Uses writable segment status and `context.confirmedPos`
  (Rime's exported `GetConfirmedPosition`). The general part ships as
  `sample/js/confirmed_prefix.js`; the pilots are in `test/spec_test.cc`.
  `reopenPreviousSegment()` turned out to mean reopening the trailing
  zero-length segment, not undoing a confirmation.
- `key_binder` in both corpora observes the incoming key, the input,
  `key_binder/bindings` and candidate highlights. A binding matches by `accept`
  and optional `match` regex, then sends key sequences back to the engine and
  changes options while keeping the highlight. Uses `context` reads and writes,
  `setOption`, `refreshNonConfirmedComposition`, `highlight`,
  `engine.processKey`, config map reads, `parseKey` and `parseSequence`. Stock
  `key_binder` already binds a literal key to a sequence; it cannot condition
  on the input, which is a processor's job.
- `partial_commit` uses `composition.syllables` to choose which part of the
  input to commit and which to keep, with the caret, selection and
  `commitText`/`clear`/`pushInput`. The original `[`/`]` half is
  `select_character`.
- `force_upper_aux` uses `composition.syllables` and `reverse()` to lock
  auxiliary codes syllable by syllable: the first press locks all, the next
  drops the last, and BackSpace unlocks. It remembers the first candidate at
  each syllable count through the update event. Uses `reverse()`,
  `context.on` and processor-only `setInput`. Wanxiang's
  `is_special_mode` becomes a tag test on the back segment.

## Reviewing host workarounds

| Component | Apparent missing capability | Conclusion |
| --- | --- | --- |
| `cold_word_drop` filter and processor | delete or suppress a dictionary entry | hiding plus a component mark list is enough; `store` persists the marks |
| `is_in_user_dict` | a "learned" flag | `type` already carries `user_table`/`user_phrase`; fragile only if a dictionary renames types |
| sbsrf `ascii_composer` | observe or override composition mode | use `engine.processor("ascii_composer", …)` to delegate to the built-in gear |
| sbsrf `selector` | condition a selector on the input | processor proxy plus writable `schema.selectKeys` |
| sbsrf `popping` | make stock `speller` pop the segment | processor proxy |
| both `key_binder` implementations | a new key object | input conditions, Rime key parsing and key injection; existing `Context` is enough |
| Wanxiang `custom_phrase` | build a translator over a dictionary from script | `engine.translator("script_translator", { namespace })` returns native candidates |

Reviewing by registered component gave seven workarounds, not the earlier nine
counted by scanning files that touched a missing capability. Working from specs
is what caught `is_in_user_dict` and the key binders.

## Syllable boundaries

Rime keeps phrase syllable splits in `Spans` vertices produced by a
`PhraseSyllabifier`. The script translator reconstructs them from the syllable
graph; the table translator uses word lengths. librime-lua exposes them through
`Segment:spans()` and `Composition:spans()`.

The host-side gap was the vertices. `Spans::vertices()` now returns them, so a
binding can do what librime-lua does:

```cpp
const an<Candidate> genuine = Candidate::GetGenuineCandidate(candidate);
const auto vertices = As<Phrase>(genuine)
                          ? As<Phrase>(genuine)->spans().vertices()
                          : vector<size_t>{genuine->start(), genuine->end()};
```

`Phrase::spans()` and `Spans::vertices()` are header-inline, so no new exported
symbol is needed; the only symbol is the already-exported
`Candidate::GetGenuineCandidate`. `src/compat/spans.cc` keeps the gear header
out of the bindings and returns one span for a candidate that is not a
`Phrase`.

The plugin converts byte offsets to JavaScript indices with the same helper used
for candidate and segment ranges:

```text
candidate.syllables      -> Array<{ start, end }> | null
composition.syllables    -> Array<{ start, end }>
```

Ranges are half-open, in order, and cover the candidate. `composition.syllables`
is the union of selected candidates' ranges and segment bounds. Both are copies;
a script never holds a `Spans` or `Phrase`.

We rejected exposing `Spans` or `Phrase`, rebuilding `ScriptSyllabifier` from
the exported `Prism` and `Syllabifier` (which duplicates Rime's DFS and
correction rules), and adding a `RIME_DLL` free function once the inline path
passed the Windows symbol guard.

## Pilots

`test/spec_test.cc` holds five minimal implementations written from specs. All
five pass.

| Pilot | Pressure on the API | Result |
| --- | --- | --- |
| A correction table rewrites a reading | change display only, keep identity | `with({comment})` is enough; no `get_genuine`-style write-through |
| Promotion into a fixed position | lookahead and a permutation | a generator plus buffers is enough; no ordering primitive |
| Hide a marked word across restarts | suppression and persistence | yielding nothing suppresses; `std` plus `JSON` persists; no delete API |
| Route a schema binding to a key sequence | condition on the input, parse Rime key syntax | `parseKey`, `parseSequence`, `engine.processKey` and a map read |
| Make a confirmed segment editable again | find the accepted prefix, write a segment status | `confirmedPos` and `setStatus` |

Together the pilots settled a list-index path fix (`@0`), a read
(`candidate.source`), a getter (`confirmedPos`), two functions (`parseKey`,
`parseSequence`) and a way to read a map (`config.get()`). The key binding and
confirmed-prefix components ship as `sample/js/key_binder.js` and
`sample/js/confirmed_prefix.js`.

## Needs the corpus cannot show

| Case | Verdict |
| --- | --- |
| Say what a candidate is beyond `type` (dictionary entry, syllables) | **No** for dictionary entries, which means exposing them; syllables are `candidate.syllables` and `composition.syllables` |
| See past an earlier filter's rewrite | **No**: core itself only asks for the type, and `source` gives it |
| Suppress or delete a dictionary entry | **No**: hiding in a filter is enough for the product; real deletion is a dictionary operation |
| Per-candidate cancellation of learning | **No**: needs the dictionary layer |
| Declarative menu ordering | **No**: four components reorder each differently and briefly; a shared helper belongs in a JavaScript library |
| Fail loudly instead of silently | **Already there**: a thrown error stops the round and is logged with the stack |
| Async or debounced work | **No**: a translator's answer is synchronous |

## Not ported

| Component | Reason |
| --- | --- |
| Wanxiang `super_tips` | compiles text files into a tips table, which is build-time data |
| Wanxiang `super_replacer` | compiles 1730 lines of replacement tables, also build-time data |
| Wanxiang `super_calculator` | needs an expression evaluator, not a host capability |
| Wanxiang `shijian` | festival data is deferred until a schema needs it |
| Wanxiang `version_display` | prints the project version; packaging |
| sbsrf `utils/calculator` | evaluates a Lua expression with a function library; rime-ice's calculator parses instead |
| rime-ice `force_gc` | JavaScript owns its heap |

Framework composition is now supported through two typed proxies rather than
a generic `component(kind, name)`. The processor and translator forms are
pinned in `test/gear_api_test.cc`. External Windows plugins are still blocked
by the upstream loader stub; the ABI guard is a manual check today.
