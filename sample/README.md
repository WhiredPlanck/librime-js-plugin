# Sample components

English | [简体中文](README.zh-CN.md)

Copy `js/` and `rime.js` into your Rime user directory, the one holding
`default.custom.yaml`, then enable the components in a schema patch.

The files under `js/` are licensed GPL-3.0-only; see `js/LICENSE`. The rest of
this directory and the plugin core are Apache-2.0. Most samples are ports from
existing schemas, and each file starts by naming its source. `pairs` and
`sort_by_pinyin` come from rime-frost's qjs branch. The lunar translator reads
its table from `js/utils/lunar.js` and needs no separate `.db` file.

## Find a sample by task

### Produce candidates

| File | What it shows |
| --- | --- |
| `js/time_translator.js` | the smallest translator |
| `js/date_translator.js` | several candidates from one input |
| `js/number_translator.js` | a trigger prefix and importing a helper module |
| `js/unicode_translator.js` | a recognizer tag and reading its trigger from the recognizer pattern |
| `js/calculator_translator.js` | parsing instead of `eval`, and candidate quality |
| `js/english_case_translator.js` | both letter cases, gated on an option |
| `js/lunar_translator.js` | a recognizer-tagged date and a template from config |
| `js/uuid_translator.js` | generating a UUID |
| `js/random_tools.js` | UUID, ULID and password candidates |
| `js/sbsrf_number_translator.js` | numeric readings and a character-by-character date |
| `js/datetime_translator.js` | five date, time and lunar forms from short codes |
| `js/number_conversion.js` | several forms of one number from a trigger |

### Filter, reorder or rewrite candidates

| File | What it shows |
| --- | --- |
| `js/is_in_user_dict.js` | marking candidates by source type |
| `js/en_spacer.js` | reading commit history |
| `js/cn_en_spacer.js` | spacing a mixed Chinese/ASCII candidate |
| `js/v_filter.js` | moving one-character candidates first |
| `js/sort_by_pinyin.js` | reordering by the reading in the comment |
| `js/aux_lookup_filter.js` | the original rime-frost `char → code` auxiliary-code filter |
| `js/corrector.js` | a correction table keyed by the pinyin comment |
| `js/reduce_english_filter.js` | lowering a configurable word list |
| `js/drop_short_filter.js` | consuming the upstream stream lazily |
| `js/long_word_filter.js` | reordering with bounded lookahead |
| `js/select_key_comment_filter.js` | `tagsMatch` and reading the schema's selection keys |
| `js/pin_cand_filter.js` | reading a config list and traversing the upstream in two loops |
| `js/autocap_filter.js` | rewriting text from the typed case |
| `js/t9_preedit.js` | showing the reading as the preedit |
| `js/postpone.js` | remembering a candidate choice across rounds |
| `js/radicals.js` | tag matching and reading a table from the user directory |

### Handle keys and component state

| File | What it shows |
| --- | --- |
| `js/cold_word_drop.js` | one module in filter and processor roles, backed by `rime.store` |
| `js/f4_processor.js` | toggling an option |
| `js/select_character.js` | rewriting the composition from the selection |
| `js/pairs.js` | committing a closing symbol; moving the system caret on macOS |
| `js/key_binder.js` | a schema binding conditioned on the input |
| `js/confirmed_prefix.js` | keeping a built sentence editable and finding its accepted prefix |
| `js/partial_commit.js` | cutting the input at a syllable and keeping the rest |
| `js/force_upper_aux.js` | locking auxiliary codes onto the input and remembering the first candidate via a subscription |
| `js/numpad_select.js` | page-aware selection from the numeric keypad while the digit row keeps typing |
| `js/user_pin.js` | one module in processor, filter and translator roles; persistent pins through `rime.store`, prompt updates and a commit hook |

### Recognise segments

| File | What it shows |
| --- | --- |
| `js/date_segmentor.js` | adding a tagged segment |

## Settings

Most samples need no configuration. These read schema settings.

### `key_binder`

Reads `key_binder/bindings` and `key_binder/tags`, which defaults to `["abc"]`.
Each binding has the shape:

```yaml
{ accept, match, send_sequence }
```

- `accept`: one key name.
- `match`: optional regular expression over the input.
- `send_sequence`: Rime's key sequence syntax.

`{option:name=true|false|toggle}` flips an option instead of sending a key.
`parseSequence` parses the keys, so `{Up}` and `{space}` behave as Rime does.

### `confirmed_prefix`

- `confirmed_prefix/option`: only act while this switch is on.
- `confirmed_prefix/digits`: whether a digit finishes the composition.

The module also exports `confirmedPrefix(context)`, which returns
`context.confirmedPos`, for schemas that calculate the accepted prefix
themselves.

### `postpone`

Acts only while the `postpone` switch is on and the caret is at the end of the
input.

### `radicals`

Reads `<user data>/lua/sbxlm/radicals.txt` and the tags in
`reverse_lookup/tags`. Under the `sbxm` schema it reads `sbxmcf.txt` instead;
a fly-code segment cleans its comment first.

### `number_conversion` and `unicode_translator`

Each reads its trigger from the second character of
`recognizer/patterns/number` or `recognizer/patterns/unicode`, and tags the
segment as it answers. A schema can move the Unicode trigger from `U` to
another letter.

### `select_character`

Reads `key_binder/select_first_character` and
`key_binder/select_last_character`.

### `partial_commit`

Handles Ctrl+digit. `partial_commit/control_digits: false` turns that off. Its
`[`/`]` half is handled by `select_character`.

### `force_upper_aux`

Reads `force_upper_aux/hotkey`, default `Tab`. The auxiliary codes come from
the reverse table for `translator/dictionary`.

### `numpad_select`

Reads `keypad_select/page_size`, default `5`. Only the keypad is consumed; the
digit row and the main keyboard are untouched.

### `user_pin`

Inspired by rime-moran's pin processor, filter and translator. Enable the
module as all three roles so the feature works end to end: Ctrl+t toggles the
selected candidate, Ctrl+minus and Ctrl+equal reorder pins, and typing
`code//word` offers a pin tip and saves the committed word. Pins live in one
`store("user_pin")` JSON record rather than a LevelDb database. Optional
settings:

- `user_pin/indicator`: candidate comment, default `"📌"`.
- `user_pin/max`: pins kept per code, default `8`.
- `user_pin/infix`: trigger between code and word, default `"//"`.
- `user_pin/prompt`: prompt prefix, default `"〔加词〕"`.
- `user_pin/toggle`, `user_pin/up`, `user_pin/down`: key names, defaulting to
  `Control+t`, `Control+minus` and `Control+equal`.

### `aux_lookup_filter`

Reads `aux_lookup_filter/file` and `frost_aux_filter/trigger_key`. The trigger
defaults to a backtick `` ` ``.

The default file is:

```text
/lua/aux_code/moqi_aux_code.txt
```

The `file` value is appended directly to `userDataDir` or `sharedDataDir`, so
a custom value must start with `/`. Do not write
`lua/aux_code/moqi_aux_code.txt`; it can produce a path such as
`.../rimelua/...`.

The file uses `char=code` rows and is read lazily on the first auxiliary
lookup. The sample ports the phrase-and-sentence filter; the original's
`char_processor` is not included. Copy `lua/aux_code/moqi_aux_code.txt` into
the user or shared data directory to use it.

### Other samples

- `pairs` moves the system caret only on macOS, through `os.exec`; elsewhere
  it commits the pair and leaves the caret to the frontend.
- `select_key_comment_filter` reads `menu/select_keys` through
  `engine.schema.selectKeys`.
- `english_case_translator` acts only while `english` is on and `ascii_mode`
  is off, matching how it is gated in Wanxiang.
- `calculator_translator`, `long_word_filter` and `pin_cand_filter` read their
  own `<name>/` sections.
- `autocap_filter` and `t9_preedit` need no configuration.

## Enable the samples

This patch shows all components in their schema chains. Pick only what the
schema needs.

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
    - js_translator@user_pin
    - script_translator
  engine/filters:
    - js_filter@user_pin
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
    - js_processor@user_pin
```

`unicode_translator` and `calculator_translator` only act on a tagged segment,
so add their recognizer patterns to the same patch:

```yaml
  recognizer/patterns/unicode: "^U[a-fA-F0-9]+$"
  recognizer/patterns/calculator: "^=.*$"
```

Settings for the configured samples:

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

The part before `@` is the component type registered by the plugin; the part
after it is the module. A bare name uses the schema-scoped and flat lookup
rules; `./name.js` and `sub/name` select a file directly. See the
[JavaScript component API](../doc/js-api.md) for the full rules.

`rime.js` demonstrates the single-file layout. Enable one of its exports by
name:

```yaml
  engine/translators:
    - js_translator@filestamp_translator
```
