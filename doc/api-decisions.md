# API decisions, and what was turned down

Every part of the v2 surface written down once: what asked for it, what the
alternative was, and what it costs. The point is that a later reader can tell a
deliberate "no" from an oversight. `doc/component-specs.md` records where each
requirement came from.

Format: **decision** — requirement — alternative — cost.

## Kept as designed

**Live candidate views with `with()`** — 66 sites across 15 scripts mutate
`cand.comment` in place, through `ShadowCandidate`. A view that returns a new
value makes the rewrite explicit and stops two candidates sharing one object.
Alternative: hand back mutable candidates. Cost: a view has a lease, and a script
must keep its own copy if it wants one.

**`type` is overridable, with `source` beside it** — the host relabels:
`simplifier` wraps a candidate in a `ShadowCandidate` of type `simplified`, and
sbsrf's `fix` and `auto_length` assign `cand.type` from a script. Core also
recovers the original label by unwrapping (`speller` and `single_char_filter`
call `GetGenuineCandidate(...)->type()`), which is why a view reads `source`.
Alternative: freeze `type` and drop provenance, which is shorter but forbids what
the built-in `simplifier` does and leaves a filter placed after it unable to
recognise a learned word. Cost: one more getter, and two names to keep straight.

**`start`, `end`, `quality` stay with the origin segment** — they say where the
candidate was found. A filter that changes them is not filtering, it is
retranslating, and learning keys off them. Cost: a script that genuinely wants a
different span must yield a new candidate.

**Segments addressed by index, never by pointer** — a segmentor rewinds the
composition and a lazily pulled translation outlives the call that started it, so
a `Segment*` goes stale. Alternative: hand out raw segments. Cost: a view throws
after the vector moves, which is a loud failure instead of a silent one.

**One scope per component, closed over its config** — 31 files put mutable state
on a module-level table (`local M = {}`), and 23 write it in `init` and read it
in `func`. One Lua module is shared by every engine in the process, so two
schemas with the same filter interfere. Alternative: expose a module-level
`init`. Cost: a component that wants shared state must say so through its own
module, which is deliberate.

**ES modules instead of `require`** — `key_binder` is independently implemented
in both sbsrf and Wanxiang, and helper libraries are copied between projects.
Alternative: a `require`-like path namespace. Cost: relative imports are resolved
against the importing file, which is one more rule in the reference.

**Errors stop the round, loudly** — 19 scripts guard with `pcall` and then
silently do nothing. Alternative: swallow. Cost: a typo in a rarely used branch
is visible the first time it runs.

**A filter consumes a translation and yields candidates** — the four ordering
filters need lookahead; the two display filters do not. A generator covers both.
Alternative: return a whole list, or return a permutation. Cost: the script must
know that reading ahead is safe (it is; the upstream replays).

**`tagsMatch(segment)` beside `filter(translation)`** — 9 of 15 sbsrf components
are tag-scoped, and rime calls `Filter::AppliesToSegment` before the menu exists.
Alternative: one handler that receives the segment too. Cost: config parsed twice;
`create()` is the place to share it.

**Host entry points catch `std::exception`** — a script may throw a `TypeError`,
a range error or a host error, and each must not unwind through rime's C++.
Alternative: catch only the plugin's own exception type. Cost: none.

**A per-round lease for lazy translations** — the first port crashed on the
second `yield` because the call scope had ended. Alternative: copy the segment
into the candidate. Cost: one indirection and a rule about when views die.

**`apiVersion`, `version`, `userDataDir`, `sharedDataDir`** — scripts need to
find their own data files and to branch on the API version. Alternative: none;
this is the minimum for a portable component.

**`parseKey(text)` is exported** — rime owns the key-name table, and a component
that compares an incoming key against a schema's `accept` needs it: writing the
table in JavaScript is thousands of names, and comparing `repr` text instead
fails for every key whose schema spelling is not rime's canonical one (the
backtick is written `\``, and comes back as `grave`). Alternative: tell authors
to write canonical names. Cost: one function; no state, no lifetime.

**`parseSequence(text)` is exported** — the same `key_binder` reads
`send_sequence`, whose syntax is rime's `KeySequence`: bare characters, braced
names, modifiers. Re-implementing it in a script is a copy of the parser, and
the first port got multi-character names wrong by sending their letters.
Alternative: parse `{...}` in JavaScript and call `parseKey` on each name; that
is the parser again, with its escaping and modifier rules. Cost: one function
over an exported `KeySequence`.

**`config.get()` reads a map** — `key_binder/bindings` and the switch list are
lists of maps, and a component reads their fields. `ConfigMap::begin()`/`end()`
are not exported from a shared rime, but the C API's `config_begin_map()` walks
the same tree inside `rime.dll`, so a map can be returned as an object without
an unexported symbol. Alternative: keep reading every field by path, which
works but makes a component repeat rime's path syntax and cannot see a key it
does not already know. Cost: a map is materialised when read, which is what an
array already does.

**The accepted prefix is a getter** — `Segmentation::GetConfirmedPosition()` is
exported and is exactly the number the editors need: the end of the last
segment at or past `selected`. Alternative: compute it over `segments` in the
script, which was the first recipe and is still correct. Cost: one getter; the
loop and the getter cannot disagree because the getter is the same function.

**List entries are named `@0` in a config path** — that is rime's own spelling,
and its typed getters accept only that, so `getString` can name a field in a
list of maps. `get()` also takes a bare integer, because that is what someone
reading a JavaScript array writes. Alternative: a bare index everywhere. Cost:
none; the two spellings name the same node, and the divergence this replaced
(v2 spelled it `0`, rime spelled it `@0`) meant a port read the list with one
API and then failed with the other.

## Rejected, with the reason

| Ask | Source | Why not |
| --- | --- | --- |
| `candidate.genuine()` / a view of the pre-shadow candidate | Wanxiang `super_filter`, `super_comment_preedit`, `auto_phrase`, `custom_phrase`; sbsrf `hint`; rime-ice `corrector` | Core unwraps a shadow for one fact only, the type, and `source` covers that. The rest is the earlier candidate's text and comment, which exist to be seen past another filter's rewrite; that is filter order, and the schema settles it. `super_comment_preedit` also writes back into the genuine candidate, which is the aliasing this API set out to remove. |
| `Memory`, `UserDb`, `Projection`, `LevelDb`, `ReverseDb` | rime-ice `search`; sbsrf `auto_length`, `hint`; Wanxiang `auto_phrase`, `super_lookup`, `charset_filter`, `context_reorder`, `super_replacer`, `super_sequence`, `super_tips` | Dictionary-layer semantics; exposing them makes the dictionary's implementation the component contract. `Memory` also has no `RIME_DLL` upstream, so it could not link on Windows. |
| Constructing a component: `Component.Translator`, `rime.Processor(...)` | sbsrf `ascii_composer`, `selector`, `popping`; Wanxiang `custom_phrase` | The script would be assembling the engine. This is the rule the whole design rests on. |
| `composition:spans()` | Wanxiang `partial_commit`, `force_upper_aux`, `super_processor` | Not in core librime; it is an addition on the Lua plugin's C++ side. Same rule: no unexported symbol. |
| `eval` / `load` | rime-ice `calc_translator`, `super_calculator` | Input as code. `sample/js/calculator_translator.js` parses instead, and is the documented pattern. |
| `collectgarbage` | rime-ice `force_gc`, Wanxiang `random_tools` | The script does not own the heap; collection is automatic. |
| `confirmHistory` / rewrite of an earlier composition | sbsrf `editor`, `sp_editor` | Would let a component rewrite what the user already committed. `reopenPreviousSegment` covers the supported case. |
| A built-in "move candidate to index n" | 4 ordering filters | Each has a different rule; a helper belongs in a JS library, since it is data shuffling, not host state. |
| A candidate deletion API | `cold_word_drop`, `is_in_user_dict` | Suppression is a filter, and `test/spec_test.cc` shows the whole component works without it. Real deletion is a dictionary operation. |

## Accepted limitations, with the recipe

These cannot be expressed, and each has a way to live with it.

**A candidate's spelling.** Only `preedit` and `comment` are readable, so a
component that needs the pinyin scrapes the comment (`［gei yu］`) the way
`corrector` does, with `translator/spelling_hints` providing it. Fragile if the
mode changes, and the alternative is exposing dictionary entries.

**Undoing a confirmation.** There is no "unconfirm" call, and
`reopenPreviousSegment()` is not one: it reopens the trailing zero-length segment
rime keeps for pending input. A processor writes `segment.setStatus("selected")`
instead, which is what sbsrf's editors do, and rime's own editor then treats the
segment as re-editable.

**Partial commit inside a segment.** Cut at a segment boundary with
`segments` and `input.slice`. Cutting inside a segment needs the input-to-commit
alignment that `spans()` would give and core librime does not have.

**Learning.** A component cannot ask rime to remember a choice. That is the
Memory decision above.

**Two components on one candidate.** A filter sees the previous filter's output,
not the dictionary's. Order the filters in the schema with that in mind.

## How this is kept honest

- `test/spec_test.cc` holds minimal implementations written from specifications:
  a correction table, a promotion, and a hide-with-persistence. If one of them
  ever needs a new surface, that is the evidence for adding it.
- `doc/contract-tests.md` maps each promise to the test that holds it, including
  the mutations that make the test fail.
- `doc/component-specs.md` records the requirement each surface came from, and
  which corpus components are still out of reach.
