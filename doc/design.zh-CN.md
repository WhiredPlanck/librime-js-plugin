# 设计说明

[English](design.md) | 简体中文

公开契约见 [JavaScript 组件 API](js-api.zh-CN.md)。本文记录 API v2 的主要取舍。

## 只暴露组件需要的语义

输入方案可以添加翻译器、过滤器、处理器和分段器。脚本能接触到的接口都服务于这四类组件。

脚本读到的是普通数据、可迭代对象、副本或带明确有效期的视图，不会拿到 librime 对象。这里没有 `Menu`、`Translation`、`Memory`、`UserDb`、`LevelDb`、`Service`、`Session` 或 `Deployer`。数据访问由窄接口承担：`dictionary()`、`reverse()`、`reverseFile()`、`userDictionary()`、`projection()`、`opencc()`、`store()`、`componentData()`、`schema()` 和 `configFile()`。

另一种做法是像 librime-lua 那样直接镜像 librime 的类图。这样会把内部表示、对象所有权和 ABI 都带进脚本契约，以后升级会更困难。

过滤器接收上游候选序列，因为有的过滤器需要预读和重排，不只改写显示内容。标签过滤单独保留为 `tagsMatch(segment)`：Rime 在建立菜单前就会判断过滤器是否适用于当前分段。

## 状态和数据归属

状态分三处：

- 模块顶层：整个进程共享；
- `create()` 闭包：单个组件实例私有；
- `engine.shared`：同一引擎的组件共享，随最后一个组件销毁而释放。

`engine.shared` 没有原型，不持久化，也不跨引擎共享。

数据分四类：

| 数据 | 所有者和生命周期 | 接口 |
| --- | --- | --- |
| 静态词典、反查表 | 方案所有，只读，用户共享 | `dictionary()`、`reverse()`、`reverseFile()` |
| 用户词典 | 用户所有，可写，跨同步和重启保留 | `userDictionary()` |
| 组件存储 | 组件所有，可写，跨重启保留，不参与学习 | `store()` |
| 组件数据目录 | 组件所有的文件，按方案或用户隔离，跨重启保留，不参与学习和 Rime 用户词典同步 | `componentData()` |

OpenCC 配置属于和方案静态词典一样的只读共享数据。`opencc()` 按相对名称先查用户目录、再查共享目录下的 `opencc/`，把 librime 的转换器包在句柄后面。文件存在但加载失败时，沿用 librime 的记录日志和空操作行为，不会让每次转换都抛错。

这四类数据要分开存放。静态数据写进用户词典，会为每个用户复制一份、进入备份和同步，还会和学习结果混在一起。`store` 保存少量状态：所有值放在内存里，每次修改重写一个 JSON 文件。大表不适合放进去。保存 40,000 条辅助码的 `Map` 可能占用约 `15 MB`，紧凑的 typed-array 索引约需 `2 MB`。`LevelDb` 是用户词典后端，不适合当通用键值存储，因此不公开。

组件数据目录给组件一块有边界的文件空间，用来放表格、导出文件或计数分片，不必把 `.userdb` 变成私有数据库。`.userdb` 带有 Rime 管理的元数据、合并规则，还要参与用户词典同步；塞入不透明的组件状态后，它会和学习词条混在一起，组件格式也会绑死在 Rime 内部的 `UserDbValue` 布局上。`componentData()` 只提供 `js-data/schema/<schemaId>/<name>/` 或 `js-data/user/<name>/` 下的相对路径文件操作，写入时原子替换，不自动同步。组件以后确实需要同步时，应在自己的文件之上另做协议。并发控制以单个文件为单位，不承诺跨文件事务或文件锁。

## 模块标识和配置

方案用 `<class>@<specifier>` 声明组件，第二个 `@` 可以指定实例别名。裸名称先查当前方案目录，再查共享方案目录，最后查扁平的 `js/` 目录。显式路径从 JS 根目录解析，不使用方案作用域。

解析后得到两个名称：

- **模块标识 `name`**：用于日志和默认候选项 `type`；
- **配置命名空间 `namespace`**：实例别名；没有别名时等于模块标识。

方案作用域属于模块标识，所以两个方案里的同名文件不会读取彼此的配置。同一模块的两个实例可以用不同别名隔离配置，同时共享模块顶层状态。

用户覆盖文件应放在被覆盖文件所在的同一作用域，这样模块标识和配置键都不变。扁平目录中的文件是显式的全局组件，不会覆盖方案目录里的同名文件。显式路径可以引用另一个方案的文件，但会让两个方案耦合。路径逃出搜索根目录时只保留文件名，因为完整路径不能作为配置键。

模块缓存以规范路径为键。同一个文件的两种引用共享一个模块实例；两个方案目录各放一份，就是两个不同的文件和实例。

## 候选项身份

Rime 只有在能从已选候选项还原出原始候选类型时才会学习。复制字段再重建候选项会丢失身份，学习也就静默失效。

组件自己生成词条时，不直接构造 `Phrase`，而是调用 `userDictionary().candidate(spec)` 或 `dictionary().candidate(spec)`，让宿主构造绑定到该词典语言的原生短语。返回值保持不透明，脚本只依赖语义操作，不接触 `Memory`、`Language` 或 `UserEntry`；Rime 原生内存仍然可以对它学习、删除和参与事务。两种词典形式的构造器和字段校验相同。短语语言按 Rime `Memory` 的规则解析：启用用户词典学习时使用 `user_dict`，否则使用词典的语言部分。

API v2 返回 Rime 候选项的**视图**。`with({...})` 产生保留同一身份的新视图，可以覆盖 `text`、`comment`、`type`、`preedit`、`quality`、`start` 或 `end`。修改范围只改变外层 shadow 在排序、关闭分段和上屏时的位置；底下的原始候选项保留原范围，仍是 Rime 学习和删除的对象。这样组件可以用较短的输入查询，同时让候选项覆盖包含辅助码的整个分段。

`type` 是可改写的类型标签，`source` 保存改写前的类型，`genuine` 返回过滤器包装下的原始候选项。普通对象或 JSON 往返没有来源信息，会变成不参与学习的新候选项。视图只在当前调用或候选序列的有效期内可用，过期访问会抛错，不会读到已释放的状态。

只读元数据也保持语义化，不暴露 librime 原始对象。`candidate.kind` 单独报告原生候选项的类别；只有 genuine 候选项是原生 `Phrase`（包括 `Sentence`）时，`candidate.phrase` 才返回冻结的 `{ language, weight, commitCount }`；过滤器 shadow 的该字段为 `null`。静态和用户词典查询结果增加 `spellings` 和 `commitCount`，`dictionary().decode(candidate)` 用新数组返回 genuine 短语的音节。这些值都是副本，不是指向 `DictEntry`、`Code`、`Language` 或 `Phrase` 的句柄。`remainingCodeLength` 等评分内部字段在有明确移植需求前不进入契约；原始短语编码只能通过 `decode()` 读取。`DictEntry::weight` 以 `phrase.weight` 和词典查询的 `weight` 暴露，与候选项 `quality` 独立，因为 Lua 组件会用它在短语候选项之间排序。

原生翻译器查询产生的候选项还带有 `queryRange`，表示产生它的查询输入中的半开区间。它记录来源，不用于呈现：`with()` 和 `genuine` 会保留它，`start`、`end` 仍使用 `context.input` 索引，供 Rime 安排位置；`toJSON()` 仍只输出普通数据。

`type` 既不是对象身份，也不是 C++ 类标签。内置组件会按它决定行为：`speller` 和 `single_char_filter` 只特别处理 `table`/`user_table`，`simplifier` 跳过 `excluded_types`，`table_translator` 用 `table`、`user_table`、`sentence` 组合短语，`punctuator` 只处理 `punct`，`commit_history` 合并相邻的同类型记录。`Phrase` 可以是 `table` 或 `phrase`，`Sentence` 固定为 `sentence`，shadow 候选项保留创建者指定的类型。确有需要时可以改类型标签来改变行为。

## 配置、上下文和事件

配置按 JavaScript 值读写，不暴露配置节点句柄。列表路径使用 Rime 的 `@0`，`get()` 也接受裸数字索引。方案和引擎配置的写入只修改内存，部署和重载仍由 Rime 负责。

`schema(id)` 通过 Rime 的已部署配置查找读取一份独立快照，不可用时返回 `null`。以 `.` 开头的标识读取顶层配置，组件无需持有活的 `Schema` 指针，也不会改动 Rime 缓存，就能查看 `default.yaml`。组件配置缓存是共享的，所以快照必须深拷贝：修改快照不能影响引擎，后续部署或切换方案也不能改变旧快照。`schema(id)` 和 `schema.config` 除了局部 `selectKeys` 之外都是只读快照。`selectKeys` 可写，便于匹配方案的 selector 配置，同时不公开 `Schema` 构造。

`configFile(file)` 把组件自己的 YAML 文件打开为 `ConfigFile`，拥有 `Config` 的全部方法，并额外提供显式 `save()`。相对路径只在 `<userDataDir>/` 下解析，绝对路径按原样使用，不查共享数据目录。文件不存在时从空配置开始；已有文件是非法 YAML 时抛错。保存必须显式调用，先写临时文件再重命名，也不会重新加载其他句柄。`Config` 和 `ConfigFile` 分开后，Rime 管理的配置仍不会被意外写回。`getInstallationId()` 也保持为只读读取 `installation.yaml` 的窄辅助函数：读取当前安装标识不应创建或保存文件。

`context.segment` 是可写视图，`context.composition` 是分段结果的只读视图，音节边界以普通区间数组提供。当前分段用视图而不是直接指针，因为 Rime 可能移动底层分段。组合操作按效果分组：

- 读取，以及不会重新计算的操作；
- 可能开始新一轮组合的输入编辑和选项修改；
- 只允许处理器或选项/属性后回调调用的同步刷新；
- Rime 处理完选择后才允许的输入改写；
- 仅提交回调可用的空输入占位请求；
- 仅处理器可用的操作。

事件订阅属于组件，组件销毁时自动取消。订阅可以选择在 Rime 自身处理器之前或之后运行。`select` 的 `after` 阶段是改写输入的安全边界，`before` 阶段和它触发的 `update` 回调不是。回调异常会记录并吞掉，不能穿过 Rime 的 C++ 栈。`update` 回调在组合过程中运行，可能重入。

组件在 `commit` 回调中调用 `context.showOnEmpty(tags?)` 请求空输入候选。Rime 没有用于空输入的分段或菜单 API：没有零长度分段时，翻译器不会运行，前端也没有菜单可显示。保留的 `placeholder` 标签、下一次更新的时机和分段形式由宿主负责，脚本不需要修改 `Composition`，也不需要了解通知器的分组。请求只生效一次，并且只有下一次更新时输入仍为空才会生效；多次调用会合并标签。rime 没有对应概念，所以这是插件特有的语义接口；名称描述的是“空输入时展示候选”这一用途，不沿用 placeholder 的内部机制。

## 按键由 Rime 解析

按键名称属于 Rime 的键表，不要复制到 JavaScript 里自己解析。比较 `repr` 会在非规范写法上出错，例如反引号会变成 `grave`。`parseKey()` 调用 Rime 的解析器，脚本只需比较 `keycode` 和 `modifier`。`parseSequence()` 支持普通字符、花括号名称和修饰键；把多字符名称拆成单个字母并不等价。

## 平台和信任边界

脚本属于受信任代码。quickjs-ng 的 `std` 和 `os` 可用，没有沙箱。脚本可以用 `std.writeFile` 写文件、用 `std.popen` 启动进程，在 Unix 上还能用 `os.exec` 执行程序或用 `os.remove` 删除文件。方案和引擎配置只改内存，这是生命周期上的取舍；`configFile()` 通过 `save()` 显式写回。文件访问本身并未禁止。

在 Windows 上，独立 DLL 或链接 `rime.lib` 的测试只能使用导出的 librime 符号。合并构建没有这条边界。新增接口的原则很简单：不依赖未导出符号；需要时基于公开头文件增加适配层，或先在上游导出。具体限制见 [Windows ABI](windows-abi.zh-CN.md)。

新增接口时依次检查：

1. 四类组件是否需要它？
2. 它表达的是语义还是内部表示？公开语义。
3. 脚本能否在组件生命周期之后持有它？需要时复制值或使用带有效期的句柄。
4. 写入是否会绕过通知、分段或学习约束？暴露操作，不暴露字段。
5. 是否依赖未导出符号？不要直接绑定。

新增名称必须经过 API 清单测试。minor 版本不直接删除名称；要删除时先弃用一个 minor 版本。

## 明确不提供的请求

| 请求 | 决定 |
| --- | --- |
| 可写的 `candidate.genuine` | 使用 `with()`；不直接改写其他过滤器的输出 |
| 原始 `Memory`、`UserDb`、`LevelDb` | 使用词典、反查和用户词典接口；组件私有文件使用 `componentData()` |
| 通用组件工厂 | 只提供有类型的处理器和翻译器代理 |
| `Spans`、`Phrase` 对象 | 改为普通音节区间、`kind` 和只读短语元数据 |
| `eval` / `load` | 计算器应解析输入；有界白名单解释器示例见[安全的 JavaScript 表达式](expression.zh-CN.md) |
| `collectgarbage` | 堆由 JavaScript 引擎管理 |
| 改写已经上屏的文本 | 使用分段状态和受支持的重新打开操作 |
| 通用候选删除 | 不输出即可隐藏；真正删除属于词典操作 |
| 取消单个候选项的学习 | 需要词典层；可以从菜单隐藏 |
| 异步处理函数 | 翻译器按同步方式响应 |

## 已知限制

- 拼音只能从 `comment` 或 `preedit` 读取；纠错组件解析显示注释，依赖拼写提示配置。
- 撤销确认要在上屏前把分段状态改回 `selected`。`reopenPreviousSegment()` 重新打开的是待处理输入，不是已确认内容。
- 分段内部的部分上屏使用 `composition.syllables` 和 `input.slice`。
- `userDictionary().learn()` 和 `forget()` 立即写入，不属于当前组合的原生学习事务；只有 `userDictionary().candidate()` 输出的候选项参与该事务。
- 过滤器看到前一个过滤器的输出，不是原始词典候选项；过滤器顺序属于方案设计的一部分。
