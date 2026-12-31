# 示例组件

[English](README.md) | 简体中文

把 `js/` 和 `rime.js` 复制到 Rime 用户目录，也就是 `default.custom.yaml` 所在目录，再在方案的 `*.custom.yaml` 中启用需要的组件。

关于随方案分发的表、缓存和保留格式的 YAML 修改，见[文件、静态数据与缓存](../doc/files.zh-CN.md)。

`js/` 下的文件采用 GPL-3.0-only，见 `js/LICENSE`。本目录的其他内容和插件核心采用 Apache-2.0。多数示例来自现有输入方案，文件开头注明了来源；`pairs` 和 `sort_by_pinyin` 来自 rime-frost 的 qjs 分支。农历翻译器直接读取 `js/utils/lunar.js`，不需要额外的 `.db` 文件。

## 按任务查找示例

### 生成候选项

| 文件 | 演示内容 |
| --- | --- |
| `js/time_translator.js` | 最小翻译器 |
| `js/date_translator.js` | 同一输入生成多个候选项 |
| `js/number_translator.js` | 触发前缀和辅助模块导入 |
| `js/unicode_translator.js` | recognizer 标签，以及从 recognizer 正则读取前缀 |
| `js/calculator_translator.js` | 用安全的 JavaScript 表达式子集代替 `eval`，设置候选项质量 |
| `js/english_case_translator.js` | 根据选项输出两种字母大小写 |
| `js/lunar_translator.js` | 处理带标签的日期分段，从配置读取模板 |
| `js/uuid_translator.js` | 生成 UUID |
| `js/random_tools.js` | 生成 UUID、ULID 和密码候选项；密码使用 `/dev/urandom` |
| `js/sbsrf_number_translator.js` | 数字读法和逐字日期 |
| `js/datetime_translator.js` | 用短代码生成五种日期、时间和农历形式 |
| `js/number_conversion.js` | 从一个触发符生成同一数字的多种形式 |

### 改写、过滤和排序

| 文件 | 演示内容 |
| --- | --- |
| `js/is_in_user_dict.js` | 按来源类型标记候选项 |
| `js/en_spacer.js` | 读取上屏历史 |
| `js/cn_en_spacer.js` | 为中英文混排候选项加空格 |
| `js/v_filter.js` | 把单字候选项前移 |
| `js/sort_by_pinyin.js` | 按注释中的读音排序，不逐个候选创建正则表达式和临时数组 |
| `js/aux_lookup_filter.js` | rime-frost 的 `char → code` 辅助码过滤 |
| `js/corrector.js` | 按拼音注释查询纠错表 |
| `js/reduce_english_filter.js` | 降低配置词表中英文单词的位置 |
| `js/drop_short_filter.js` | 惰性消费上游候选序列 |
| `js/long_word_filter.js` | 用有限预读调整长词位置 |
| `js/select_key_comment_filter.js` | `tagsMatch` 和方案选择键 |
| `js/pin_cand_filter.js` | 读取配置列表，分两次遍历上游 |
| `js/autocap_filter.js` | 按用户输入的大小写改写文本 |
| `js/t9_preedit.js` | 把读音显示为预编辑文本 |
| `js/postpone.js` | 跨轮次记住候选位置 |
| `js/radicals.js` | 标签匹配和读取用户目录中的表文件 |

### 处理按键和维护状态

| 文件 | 演示内容 |
| --- | --- |
| `js/cold_word_drop.js` | 同一模块充当过滤器和处理器，用 `rime.store` 保存状态 |
| `js/f4_processor.js` | 切换选项 |
| `js/select_character.js` | 按选择结果改写输入组合 |
| `js/pairs.js` | 上屏成对符号；macOS 上移动系统光标 |
| `js/key_binder.js` | 根据输入内容决定是否执行方案按键绑定 |
| `js/confirmed_prefix.js` | 让已生成的句子保持可编辑，查找已确认前缀 |
| `js/partial_commit.js` | 在音节边界截断输入并保留其余部分 |
| `js/force_upper_aux.js` | 把辅助码锁定到输入中，通过订阅记住首个候选项 |
| `js/numpad_select.js` | 小键盘选词，区分翻页；数字键行继续正常输入 |
| `js/user_pin.js` | 同一模块承担处理器、过滤器和翻译器角色；用 `rime.store` 保存固定词，更新提示并订阅上屏事件 |
| `js/sharded_pins.js` | 方案作用域的 `componentData()` 哈希分片；处理器和过滤器通过 `engine.shared` 共用缓存 |
| `js/input_stats.js` | 用户作用域的 `componentData()` 按日分片；每次上屏批量写一个文件，翻译器跨安装汇总 |

### 识别分段

| 文件 | 演示内容 |
| --- | --- |
| `js/date_segmentor.js` | 添加带标签的分段 |

## 配置项

多数示例不需要配置。下面列出例外。

### `key_binder`

读取 `key_binder/bindings` 和 `key_binder/tags`，后者默认是 `["abc"]`。每个绑定采用：

```yaml
{ accept, match, send_sequence }
```

- `accept`：一个按键名称。
- `match`：可选的正则表达式，匹配当前输入。
- `send_sequence`：Rime 的按键序列语法。

`{option:name=true|false|toggle}` 表示切换选项，不发送按键。`parseSequence` 负责解析按键，因此 `{Up}`、`{space}` 与 Rime 自身的行为一致。

### `confirmed_prefix`

- `confirmed_prefix/option`：只有开关打开时才处理。
- `confirmed_prefix/digits`：决定数字键是否结束当前组合。

模块还导出 `confirmedPrefix(context)`，返回 `context.confirmedPos`，供需要自行计算已确认前缀的方案使用。

### `postpone`

只有 `postpone` 开关打开且光标位于输入末尾时才生效。

### `radicals`

默认读取 `<user data>/lua/sbxlm/radicals.txt` 和 `reverse_lookup/tags`。在 `sbxm` 方案下改读 `sbxmcf.txt`；飞码分段会先清理注释。

### `random_tools`

配置项有 `random_tools/uuid`、`random_tools/uuid7`、`random_tools/ulid`、`random_tools/password`、`random_tools/password_special`、`random_tools/password_lengths` 和 `random_tools/chars/{upper,lower,digit,special}`。UUID 和 ULID 是使用 `Math.random` 生成的标识符，密码使用 `/dev/urandom`。如果系统随机设备不可用（例如 Windows），组件不会退回 `Math.random`，而是不提供密码候选项。

### `number_conversion` 和 `unicode_translator`

分别从 `recognizer/patterns/number`、`recognizer/patterns/unicode` 的第二个字符取得触发符，并在响应时给分段添加标签。方案可以把 Unicode 触发符从 `U` 换成其他字母。

### `select_character`

读取：

- `key_binder/select_first_character`
- `key_binder/select_last_character`

### `partial_commit`

处理 Ctrl+数字。设置 `partial_commit/control_digits: false` 可关闭这部分行为；`[`、`]` 对应的功能由 `select_character` 实现。

### `force_upper_aux`

读取 `force_upper_aux/hotkey`，默认 `Tab`。辅助码来自 `translator/dictionary` 对应的反查表。

### `numpad_select`

读取 `keypad_select/page_size`，默认 `5`。只消费小键盘按键，不处理数字键行和主键盘。

### `user_pin`

灵感来自 rime-moran 的固定词处理器、过滤器和翻译器。模块需要同时启用为这三种角色，功能才完整：Ctrl+t 切换当前候选项的固定状态，Ctrl+minus 和 Ctrl+equal 调整顺序，输入 `code//word` 会给出提示，上屏时再把当前分段选中的候选项固定到该分段的编码下。提示和学习都使用当前分段的区间，过滤器会过滤掉上游的重复候选项。固定词保存在一条 `store("user_pin")` JSON 记录中，不依赖 LevelDb 数据库。可选配置：

- `user_pin/indicator`：候选项注释，默认 `"📌"`。
- `user_pin/max`：每个编码保留的固定词数量，默认 `8`。
- `user_pin/infix`：编码和词之间的触发符，默认 `"//"`。
- `user_pin/prompt`：提示前缀，默认 `"〔加词〕"`。
- `user_pin/toggle`、`user_pin/up`、`user_pin/down`：按键名，默认分别为 `Control+t`、`Control+minus`、`Control+equal`。

### `sharded_pins`

`user_pin` 的 `componentData()` 对照示例，使用方案作用域的小型分片表。模块需要同时启用为处理器和过滤器：Ctrl+t 切换所选候选项的固定状态，Ctrl+minus 和 Ctrl+equal 调整顺序。固定词按 32 个哈希桶存放在 `<userDataDir>/js-data/schema/<schemaId>/sharded_pins/shards/NN.json`，修改一个编码只重写它所在的桶；处理器和过滤器通过 `engine.shared` 共用缓存。分片记录按编码排序；损坏的分片文件会记录警告并当作空表，下一次写入该桶时覆盖修复。可选配置：

- `sharded_pins/indicator`：候选项注释，默认 `"📌"`。
- `sharded_pins/max`：每个编码保留的固定词数量，默认 `8`。
- `sharded_pins/toggle`、`sharded_pins/up`、`sharded_pins/down`：按键名，默认分别为 `Control+t`、`Control+minus`、`Control+equal`。

### `input_stats`

按日分片的小型计数器，作用域为用户。模块需要同时启用为处理器和翻译器。每次上屏更新 `<userDataDir>/js-data/user/input_stats/schemas/<schemaId>/<installation>/<YYYYMMDD>.json`。处理器把上屏次数和字数合并成一次原子写入；翻译器列出多个安装下的匹配分片并汇总。输入 `stats` 查看今日，`stats/YYYY`、`stats/YYYYMM`、`stats/YYYYMMDD` 按日期前缀查询，`stats/all` 汇总当前方案的全部记录；其他 `stats/...` 查询不返回候选项。

- `input_stats/installation`：路径中使用的设备名。省略或为空白时先使用 `getInstallationId()` 从 `installation.yaml` 读取，读不到再用 `"local"`。
- `input_stats/prefix`：查询前缀，默认 `"stats"`。

### `calculator_translator`

对带 `calculator` 标签的分段求值，只支持安全的 JavaScript 表达式子集。解析器和白名单解释器位于 `js/utils/expression.js` 与 `js/utils/expression/`，不使用 `eval`、`Function`，也不暴露宿主对象。语法、内置对象、限制、扩展函数和安全说明见[安全的 JavaScript 表达式](../doc/expression.zh-CN.md)。

- `calculator_translator/prefix`：触发前缀，默认 `"="`。
- `calculator_translator/show_prefix`：是否把去掉前缀后的表达式放进候选项 preedit，默认 `false`。
- `calculator_translator/result_comment`：结果注释，默认 `"计算"`。
- `calculator_translator/equation_comment`：算式注释，默认 `"算式"`。
- `calculator_translator/error_comment`：错误注释前缀，默认 `"无法计算"`。

表达式成功时先给出质量为 `100000` 的格式化结果，再给出 `${source}=${result}`；语法、求值或限制出错时，给出一个回显输入、注释为 `${error_comment}：${message}` 的候选项。数字按 JavaScript 语义计算，`=1/0` 得到 `Infinity`。

### `aux_lookup_filter`

读取 `aux_lookup_filter/file` 和 `frost_aux_filter/trigger_key`。触发键默认是反引号 `` ` ``。

表文件默认值：

```text
/lua/aux_code/moqi_aux_code.txt
```

`file` 会直接追加到 `userDataDir` 或 `sharedDataDir` 后面，所以自定义值必须以 `/` 开头。例如，不要写成 `lua/aux_code/moqi_aux_code.txt`，否则可能拼成 `.../rimelua/...`。

文件采用 `char=code` 格式，首次辅助码查询时才读取。查询直接扫描已排序的 typed array，匹配和变体查找尽量减少临时分配；同一长度的候选分组少于两条时，也会跳过变体表。示例移植了词组和句子过滤器，没有移植原项目的 `char_processor`。使用时还要把 `lua/aux_code/moqi_aux_code.txt` 放进用户或共享数据目录。

### 其他示例

- `pairs`：只在 macOS 上通过 `os.exec` 移动系统光标；其他平台上屏成对符号，把光标交给前端处理。
- `select_key_comment_filter`：通过 `engine.schema.selectKeys` 读取 `menu/select_keys`。
- `english_case_translator`：只有 `english` 选项打开且 `ascii_mode` 关闭时才生效。
- `calculator_translator`、`long_word_filter`、`pin_cand_filter`：读取各自的 `<name>/` 配置节。
- `autocap_filter`、`t9_preedit`：不需要配置。

## 启用示例

下面是一份完整的组件链示例。不必全部照抄，可以按方案需要选取：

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

`unicode_translator` 和 `calculator_translator` 只处理带相应标签的分段，所以还要在同一个补丁中设置 recognizer：

```yaml
  recognizer/patterns/unicode: "^U[a-fA-F0-9]+$"
  recognizer/patterns/calculator: "^=.*$"
```

读取配置的示例还需要：

```yaml
  calculator_translator:
    prefix: "="
    show_prefix: false
    result_comment: "计算"
    equation_comment: "算式"
    error_comment: "无法计算"
  long_word_filter:
    count: 2                      # 提升多少个词
    idx: 4                        # 前 idx-1 个候选项保持不动
  pin_cand_filter:
    - "l\t了 啦"                    # 编码、制表符，再按顺序列出文本
    - "ni hao\t你好"                # 也匹配简写 nih
```

`@` 前是插件注册的组件类型，后是模块。裸名称会按方案作用域和扁平目录查找；`./name.js`、`sub/name` 直接指定文件。完整规则见 [JavaScript 组件 API](../doc/js-api.zh-CN.md)。

`rime.js` 演示单文件多组件布局，按导出名启用：

```yaml
  engine/translators:
    - js_translator@filestamp_translator
```
