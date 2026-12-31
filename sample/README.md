# Sample components

English | [简体中文](README.zh-CN.md)

Copy `js/` and `rime.js` into your Rime user directory, the one holding
`default.custom.yaml`, then enable the components in a schema patch.

For schema-distributed tables, caches and text-preserving YAML edits, see
[Files, static data and caches](../doc/files.md).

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
| `js/calculator_translator.js` | a safe JavaScript expression subset without `eval`, and candidate quality |
| `js/english_case_translator.js` | both letter cases, gated on an option |
| `js/lunar_translator.js` | a recognizer-tagged date and a template from config |
| `js/uuid_translator.js` | generating a UUID |
| `js/random_tools.js` | UUID, ULID and password candidates; passwords use `/dev/urandom` |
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
| `js/sort_by_pinyin.js` | reordering by the reading in the comment without a regexp per candidate |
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
| `js/sharded_pins.js` | schema-scoped `componentData()` hash shards shared by a processor and filter through `engine.shared` |
| `js/input_stats.js` | user-scoped `componentData()` daily shards written in one batch per commit and summed across installations by a translator |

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

### `random_tools`

Reads `random_tools/uuid`, `random_tools/uuid7`, `random_tools/ulid`,
`random_tools/password`, `random_tools/password_special`,
`random_tools/password_lengths` and
`random_tools/chars/{upper,lower,digit,special}`. UUID and ULID are identifiers
generated with `Math.random`; passwords use `/dev/urandom`. When the system
random device is unavailable (for example on Windows), the component omits
password candidates instead of falling back to `Math.random`.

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

Inspired by rime-moran's pin processor, filter and translator. Enable the module
in all three roles for the full feature: Ctrl+t toggles the selected candidate,
Ctrl+minus and Ctrl+equal reorder pins, and typing `code//word` shows a pin tip;
on commit, the selected candidate of the active segment is pinned under that
segment's code. Prompts and learning use the active segment's range, and the
filter drops duplicate candidates from upstream. Pins live in
one `store("user_pin")` JSON record rather than a LevelDb database. Optional
settings:

- `user_pin/indicator`: candidate comment, default `"📌"`.
- `user_pin/max`: pins kept per code, default `8`.
- `user_pin/infix`: trigger between code and word, default `"//"`.
- `user_pin/prompt`: prompt prefix, default `"〔加词〕"`.
- `user_pin/toggle`, `user_pin/up`, `user_pin/down`: key names, defaulting to
  `Control+t`, `Control+minus` and `Control+equal`.

### `sharded_pins`

The `componentData()` counterpart to `user_pin`, using a small schema-scoped
sharded table. Enable the module as both a processor and a filter. Ctrl+t
toggles the selected candidate's pin; Ctrl+minus and Ctrl+equal reorder pins.
Pins live in 32 hash buckets under
`<userDataDir>/js-data/schema/<schemaId>/sharded_pins/shards/NN.json`; editing
one code rewrites only its bucket, and both roles share one cache through
`engine.shared`. Shard entries are sorted by code; a malformed shard logs a
warning and is treated as empty, then overwritten on the next write to that
bucket. Optional settings:

- `sharded_pins/indicator`: candidate comment, default `"📌"`.
- `sharded_pins/max`: pins kept per code, default `8`.
- `sharded_pins/toggle`, `sharded_pins/up`, `sharded_pins/down`: key names,
  defaulting to `Control+t`, `Control+minus` and `Control+equal`.

### `input_stats`

Shows a small user-scoped daily counter. Enable the module as both a processor
and a translator. Each commit updates one day file under
`<userDataDir>/js-data/user/input_stats/schemas/<schemaId>/<installation>/<YYYYMMDD>.json`.
The processor batches the commit count and character count into one atomic
write; the translator lists matching shards across installations and sums
them. Type `stats` for today, `stats/YYYY`, `stats/YYYYMM` or
`stats/YYYYMMDD` for a date prefix, or `stats/all` for all stored days; other
`stats/...` queries return no candidates.

- `input_stats/installation`: device label used in the path. When omitted or
  blank, the sample uses `getInstallationId()` from `installation.yaml`, then
  `"local"`.
- `input_stats/prefix`: query prefix, default `"stats"`.

### `calculator_translator`

Evaluates a safe subset of JavaScript expressions for segments tagged
`calculator`. The parser and whitelist interpreter live in
`js/utils/expression.js` and `js/utils/expression/`; it never uses `eval` or
`Function`, and never exposes host objects. See [Safe JavaScript expressions](../doc/expression.md)
for syntax, built-ins, limits, extension functions and security notes.

- `calculator_translator/prefix`: trigger prefix, default `"="`.
- `calculator_translator/show_prefix`: show the expression with the prefix
  removed as the candidate preedit, default `false`.
- `calculator_translator/result_comment`: result comment, default `"计算"`.
- `calculator_translator/equation_comment`: equation comment, default `"算式"`.
- `calculator_translator/error_comment`: error prefix, default `"无法计算"`.

A successful expression offers the formatted result with quality `100000`, then
`${source}=${result}`. A syntax, evaluation or limit error offers one candidate
echoing the source, with comment `${error_comment}：${message}`. Numbers follow
JavaScript semantics: `=1/0` yields `Infinity`.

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
lookup. Lookups scan sorted typed arrays and avoid unnecessary allocations
during matching and variant lookup; a variant table is skipped for same-length
groups with fewer than two entries. The sample ports the phrase-and-sentence
filter; the original's `char_processor` is not included. Copy
`lua/aux_code/moqi_aux_code.txt` into the user or shared data directory to use
it.

### Other samples

- `pairs` moves the system caret only on macOS, through `os.exec`; elsewhere
  it commits the pair and leaves the caret to the frontend.
- `select_key_comment_filter` reads `menu/select_keys` through
  `engine.schema.selectKeys`.
- `english_case_translator` acts only while `english` is on and `ascii_mode`
  is off.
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
    - js_translator@input_stats
    - script_translator
  engine/filters:
    - js_filter@user_pin
    - js_filter@sharded_pins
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
    - js_processor@sharded_pins
    - js_processor@input_stats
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
    show_prefix: false
    result_comment: "计算"
    equation_comment: "算式"
    error_comment: "无法计算"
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
