# Sample components

Copy `js/` and `rime.js` into your rime user directory (the same one that holds
`default.custom.yaml`), then enable the components in a schema patch.

| File | Component type | What it shows |
| --- | --- | --- |
| `js/date_translator.js` | translator | several candidates from one input |
| `js/time_translator.js` | translator | the simplest translator |
| `js/number_translator.js` | translator | a prefix, and reading a helper module |
| `js/unicode_translator.js` | translator | a recognizer tag, and a config-driven prefix |
| `js/calculator_translator.js` | translator | parsing instead of `eval`, and candidate quality |
| `js/english_case_translator.js` | translator | offering both letter cases, gated on an option |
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
| `js/key_binder.js` | processor | a schema binding conditioned on the input |
| `js/confirmed_prefix.js` | processor | keeping a built sentence editable, and finding its accepted prefix |

The last eight are ports of components from existing schemas, kept close to the
originals; each file opens by naming the project it came from. They also show
how a real component reads its own settings:

- `key_binder` reads `key_binder/bindings`, a list of maps read as data, and
  `key_binder/tags`, which defaults to `["abc"]`. Each binding is
  `{ accept, match, send_sequence }`, with `match` optional and
  `{option:name=toggle}` allowed anywhere in the sequence. `send_sequence` is
  parsed with `parseSequence`, so it follows rime's own key syntax.
- `confirmed_prefix` reads `confirmed_prefix/option`, a switch it acts only
  while on, and `confirmed_prefix/digits`, whether a digit counts as a key that
  finishes the composition. It exports `confirmedPrefix(context)`, which is
  `context.confirmedPos`, for a scheme that wants the accepted prefix to do its
  own arithmetic.
- `postpone` acts only while the `postpone` switch is on and the caret is at
  the end of the input.
- `radicals` reads `<user data>/lua/sbxlm/radicals.txt` and the tags in
  `reverse_lookup/tags`; a fly-code segment cleans its comment first.
- `number_conversion` takes its trigger from the second character of
  `recognizer/patterns/number`, and tags the segment as it answers.
- `select_character` reads `key_binder/select_first_character` and
  `key_binder/select_last_character`; `autocap_filter` and `t9_preedit` need no
  settings.

The part after `@` is the module, and the part before it is the component type
the plugin registers. A bare name resolves to `js/<name>.js`; `./name.js` and
`sub/name` pick a file directly. `rime.js` demonstrates the single-file layout
described in [../doc/js-api.md](../doc/js-api.md).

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
```

Two of the translators only act on a tagged segment, so their recognizer
patterns go in the same patch:

```yaml
  recognizer/patterns/unicode: "^U[a-fA-F0-9]+$"
  recognizer/patterns/calculator: "^=.*$"
```

Four components read their own settings from their schema section, below
`<name>/`, where `<name>` is the part after `@`:

```yaml
  unicode_translator: {}          # the defaults are fine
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

`select_key_comment_filter` needs nothing of its own: it reads
`menu/select_keys` through `engine.schema.selectKeys`.

`english_case_translator` acts only while the `english` switch is on and
`ascii_mode` is off, which mirrors how it is gated in Wanxiang. Turn the switch
on in a schema or by key binding before expecting it to contribute.

The single-file sample is enabled the same way, by the exported name:

```yaml
  engine/translators:
    - js_translator@filestamp_translator
```
