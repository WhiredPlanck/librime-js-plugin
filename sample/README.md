# Sample components

Copy `js/` and `rime.js` into your rime user directory (the same one that holds
`default.custom.yaml`), then enable the components in a schema patch.

| File | Component type |
| --- | --- |
| `js/date_translator.js` | translator |
| `js/time_translator.js` | translator |
| `js/number_translator.js` | translator |
| `js/date_segmentor.js` | segmentor |
| `js/drop_short_filter.js` | filter |
| `js/f4_processor.js` | processor |

The part after `@` is the file name; the part before it is the component type
the plugin registers. `rime.js` demonstrates the single-file layout described in
[../doc/js-api.md](../doc/js-api.md).

```yaml
# in a *.custom.yaml
patch:
  engine/segmentors:
    - ascii_segmentor
    - matcher
    - qjs_segmentor@date_segmentor
    - abc_segmentor
    - punct_segmentor
    - fallback_segmentor
  engine/translators:
    - punct_translator
    - table_translator
    - qjs_translator@date_translator
    - qjs_translator@time_translator
    - qjs_translator@number_translator
    - script_translator
  engine/filters:
    - uniquifier
    - qjs_filter@drop_short_filter
  engine/processors:
    - ascii_composer
    - recognizer
    - key_binder
    - speller
    - punctuator
    - selector
    - navigator
    - express_editor
    - qjs_processor@f4_processor
```

The single-file sample is enabled the same way, by the exported name:

```yaml
  engine/translators:
    - qjs_translator@filestamp_translator
```
