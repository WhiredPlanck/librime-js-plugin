# Sample components

The files under `js/` are licensed GPL-3.0-only; see `js/LICENSE`. The
rest of this directory and the plugin core are Apache-2.0.

Copy `js/` and `rime.js` into your rime user directory (the same one that holds
`default.custom.yaml`), then enable the components in a schema patch.

| File | Component type | What it shows |
| --- | --- | --- |
| `js/date_translator.js` | translator | several candidates from one input |
| `js/time_translator.js` | translator | the simplest translator |
| `js/number_translator.js` | translator | a prefix, and reading a helper module |
| `js/unicode_translator.js` | translator | a recognizer tag, and a prefix read from the recognizer pattern |
| `js/calculator_translator.js` | translator | parsing instead of `eval`, and candidate quality |
| `js/english_case_translator.js` | translator | offering both letter cases, gated on an option |
| `js/lunar_translator.js` | translator | a date tagged by a recognizer, and a template from config |
| `js/is_in_user_dict.js` | filter | marking candidates by their source type |
| `js/cold_word_drop.js` | filter and processor | one module in two roles, backed by `rime.store` |
| `js/en_spacer.js` | filter | reading the commit history |
| `js/cn_en_spacer.js` | filter | spacing a mixed Chinese/ASCII candidate |
| `js/v_filter.js` | filter | moving one-character candidates first |
| `js/sort_by_pinyin.js` | filter | reordering by the reading in the comment |
| `js/aux_lookup_filter.js` | filter | the original rime-frost `char → code` aux filter |
| `js/uuid_translator.js` | translator | generating an identifier |
| `js/corrector.js` | filter | a correction table keyed by the pinyin comment |
| `js/reduce_english_filter.js` | filter | lowering a configurable word list |
| `js/random_tools.js` | translator | UUID, ULID and password candidates |
| `js/sbsrf_number_translator.js` | translator | a numeric reading and a character-by-character date |
| `js/datetime_translator.js` | translator | five date/time/lunar forms from short codes |
| `js/date_segmentor.js` | segmentor | adding a tagged segment |
| `js/drop_short_filter.js` | filter | consuming the upstream lazily |
| `js/long_word_filter.js` | filter | reordering with a bounded lookahead |
| `js/select_key_comment_filter.js` | filter | `tagsMatch`, and reading the schema's select keys |
| `js/pin_cand_filter.js` | filter | a config list, and reading the upstream in two loops |
| `js/f4_processor.js` | processor | toggling an option |
| `js/autocap_filter.js` | filter | rewriting text from the typed case |
| `js/t9_preedit.js` | filter | showing the reading as the preedit |
| `js/postpone.js` | filter | remembering a choice across rounds |
| `js/radicals.js` | filter | a tag, and a table from the user directory |
| `js/number_conversion.js` | translator | many forms of one number, from a trigger |
| `js/select_character.js` | processor | rewriting the composition from the selection |
| `js/pairs.js` | processor | committing a closing symbol, and moving the system caret on macOS |
| `js/key_binder.js` | processor | a schema binding conditioned on the input |
| `js/confirmed_prefix.js` | processor | keeping a built sentence editable, and finding its accepted prefix |
| `js/partial_commit.js` | processor | cutting the input at a syllable and keeping the rest |
| `js/force_upper_aux.js` | processor | locking auxiliary codes onto the input, and a subscription that remembers the first candidate |
| `js/numpad_select.js` | processor | selecting from the numeric keypad, page-aware, while the digit row keeps typing |

The original `gaboolic/rime-frost` master is a Lua schema, and
`aux_lookup_filter` follows its `char=code` table. `pairs` and
`sort_by_pinyin` come from the qjs branch.

Many of the files below are ports of components from existing schemas, kept
close to the originals; each file opens by naming the project it came from. The lunar
translator reads the table in `js/utils/lunar.js`, so it needs no `.db` file.

## Settings

Most samples need no configuration. The ones that do:

- `key_binder` reads `key_binder/bindings`, a list of maps, and
  `key_binder/tags`, which defaults to `["abc"]`. Each binding is
  `{ accept, match, send_sequence }`: `accept` is one key name, `match` is an
  optional regular expression over the input, and `send_sequence` is rime's key
  syntax. An entry written `{option:name=true|false|toggle}` flips an option
  instead of sending a key. `parseSequence` parses the keys, so `{Up}` and
  `{space}` behave as rime does.
- `confirmed_prefix` reads `confirmed_prefix/option`, a switch it acts only
  while on, and `confirmed_prefix/digits`, whether a digit counts as a key that
  finishes the composition. It exports `confirmedPrefix(context)`, which is
  `context.confirmedPos`, for a scheme that wants the accepted prefix to do its
  own arithmetic.
- `postpone` acts only while the `postpone` switch is on and the caret is at
  the end of the input.
- `radicals` reads `<user data>/lua/sbxlm/radicals.txt` and the tags in
  `reverse_lookup/tags`; under the `sbxm` schema it reads `sbxmcf.txt` instead,
  and a fly-code segment cleans its comment first.
- `number_conversion` takes its trigger from the second character of
  `recognizer/patterns/number`, and tags the segment as it answers.
- `select_character` reads `key_binder/select_first_character` and
  `key_binder/select_last_character`.
- `partial_commit` handles Ctrl+digit; `partial_commit/control_digits: false`
  turns that off. Its `[`/`]` half is `select_character` above.
- `force_upper_aux` handles `force_upper_aux/hotkey`, default `Tab`, and reads
  `translator/dictionary`; its reverse table supplies the auxiliary codes.
- `numpad_select` reads `keypad_select/page_size`, default 5. The digit row and
  the main keyboard are untouched; only the keypad is consumed.
- `aux_lookup_filter` is the original rime-frost shape: it reads
  `aux_lookup_filter/file`, relative to the user data directory and then the
  shared one; the default is `/lua/aux_code/moqi_aux_code.txt` (`char=code`).
  The file is read lazily on the first auxiliary lookup. The trigger is
  `frost_aux_filter/trigger_key`, default `` ` ``. The sample ports the
  phrase-and-sentence filter; the original's `char_processor` is not included.
- `pairs` moves the system caret only on macOS, through `os.exec`; elsewhere it
  commits the pair and leaves the caret to the frontend.
- `unicode_translator` takes its trigger from the second character of
  `recognizer/patterns/unicode`, so the schema can move it from `U` to another
  letter.
- `calculator_translator`, `long_word_filter` and `pin_cand_filter` read their
  own `<name>/` section.

`select_key_comment_filter` reads `menu/select_keys` through
`engine.schema.selectKeys`; `english_case_translator` acts only while the
`english` switch is on and `ascii_mode` is off, mirroring how it is gated in
Wanxiang. `autocap_filter` and `t9_preedit` need no settings.

The part after `@` is the module, and the part before it is the component type
the plugin registers. A bare name resolves to `js/<name>.js`; `./name.js` and
`sub/name` pick a file directly. `rime.js` demonstrates the single-file layout
described in [../doc/js-api.md](../doc/js-api.md).

## Enabling the samples

```yaml
# in a *.custom.yaml
patch:
  engine/segmentors:
    - ascii_segmentor
    - matcher
    - js_segmentor@date_segmentor
    - abc_segmentor
    - punct_segmentor
    - fallback_segmentor
  engine/translators:
    - punct_translator
    - table_translator
    - js_translator@date_translator
    - js_translator@time_translator
    - js_translator@number_translator
    - js_translator@unicode_translator
    - js_translator@calculator_translator
    - js_translator@english_case_translator
    - script_translator
  engine/filters:
    - uniquifier
    - js_filter@drop_short_filter
    - js_filter@long_word_filter
    - js_filter@select_key_comment_filter
    - js_filter@pin_cand_filter
    - js_filter@aux_lookup_filter
  engine/processors:
    - ascii_composer
    - recognizer
    - key_binder
    - speller
    - punctuator
    - selector
    - navigator
    - express_editor
    - js_processor@f4_processor
    - js_processor@key_binder
    - js_processor@confirmed_prefix
    - js_processor@partial_commit
    - js_processor@force_upper_aux
    - js_processor@numpad_select
```

`aux_lookup_filter` also needs `lua/aux_code/moqi_aux_code.txt` in the user or
shared data directory; see its settings note above.

Two translators only act on a tagged segment, so their recognizer patterns go in
the same patch:

```yaml
  recognizer/patterns/unicode: "^U[a-fA-F0-9]+$"
  recognizer/patterns/calculator: "^=.*$"
```

Settings for the components that read them:

```yaml
  calculator_translator:
    prefix: "="
    showPrefix: false
  long_word_filter:
    count: 2                      # how many words to promote
    idx: 4                        # leave the first idx-1 candidates alone
  pin_cand_filter:
    - "l\t了 啦"                    # a code, a tab, then the texts in order
    - "ni hao\t你好"                # also matches the short form "nih"
```

The single-file sample is enabled the same way, by the exported name:

```yaml
  engine/translators:
    - js_translator@filestamp_translator
```
