# 文件、静态数据与缓存

[English](files.md) | 简体中文

插件接口已经覆盖了大部分结构化数据：`dictionary()`、`reverse()`、`reverseFile()`、`userDictionary()`、`store()`、`componentData()`、`schema()`、`configFile()` 和 `opencc()`。如果需要读取随方案分发的表、维护可重建的缓存，或手动修改用户的 YAML 文件，可以直接使用 quickjs-ng 的 `std` 和 `os` 模块。本文说明这些文件的处理方式。

脚本属于受信任代码，`std` 和 `os` 没有沙箱限制。信任边界见[设计说明](design.zh-CN.md)。

## 选择存储方式

| 需求 | 使用 | 说明 |
| --- | --- | --- |
| 少量组件 JSON 状态 | `store(name)` | 全部放在内存，每次修改重写一个文件 |
| 组件自己的表、分片或导出文件 | `componentData(engine, { name, scope })` | 使用 `js-data/` 下的相对路径；按文件原子替换；不参与 Rime 用户词典同步 |
| 随方案分发的静态数据 | `dictionary()`、`reverse()`、`reverseFile()` 或 `std.loadFile()` | 脚本只读；先查 `<userDataDir>`，再查 `<sharedDataDir>` |
| 可重建的二进制/索引缓存，或用户可见文件 | `<userDataDir>` 下的 `std` / `os` 用法 | 路径检查、临时文件、恢复都由你负责；没有跨进程锁 |
| 需要跟随用户同步的学习数据 | `userDictionary()` | userdb 格式、合并规则和学习事务由 Rime 管理 |
| 按结构读写组件 YAML | `configFile(file)` | 读写结构化值，需显式 `save()`；注释和格式可能变化 |
| 按文本修改用户 YAML | `std.loadFile()` + 原子替换 | 仅在必须保留注释或格式时使用，修改范围要窄 |

不要写入 `<sharedDataDir>` 或 Rime 程序安装目录中的文件。某个组件自己的文件优先用 `componentData()`；需要用户可见、可离线预编译或被多个组件共享时，再用 `std` 写到 `<userDataDir>`。`componentData()` 不参与 Rime 用户词典同步，`userDictionary()` 也不是通用键值存储；详见[移植现有组件](porting.zh-CN.md#数据与状态)。

### 需要同步的数据放进用户词典

学习词条或类似词条的记录需要跟随用户跨设备时，应保存为用户词典条目，不要写成 JSON 文件。在 `create()` 中打开专门的用户词典句柄，用 `learn({ text, customCode }, commits)` 添加记录，用 `lookup(code, { predictive, limit })` 读回。使用单独的词典名（例如 `userDictionary("predict")`）可以把预测记录和方案的主学习词典分开。如果让 Rime 通过 `userDictionary().candidate(spec)` 学习组件输出的候选项，学习仍会发生在正常的组合事务中。

`.userdb` 的格式和同步合并规则由 Rime 管理，合并规则不是“最后原子重命名的文件胜出”。设计 `text`、`customCode` 和提交次数时，要考虑两台设备合并后的结果，不要把任意配置数据塞进词典条目。`componentData()` 的文件不会被 Rime 同步；如果确实需要同步，组件得自己实现协议。

## 路径和静态表

显式导入模块，并使用 `rime` 导出的路径：

```js
import * as std from "std";
import * as os from "os";
import { userDataDir, sharedDataDir } from "rime";

function readTable(relative) {
    // 方案配置属于受信任输入，但仍先排除意外逃逸和有歧义的路径。
    if (typeof relative !== "string" || !relative.startsWith("/") ||
        relative.includes("..")) {
        return null;
    }
    for (const root of [userDataDir, sharedDataDir]) {
        const text = std.loadFile(root + relative);
        if (text !== null) return text.replace(/^\uFEFF/, "");
    }
    return null;
}
```

`std.loadFile(path)` 返回 UTF-8 文本，文件不存在时返回 `null`。读取二进制时使用 `std.loadFile(path, { binary: true })` 取得 `Uint8Array`；需要增量读取时使用 `std.open(path, "rb")`。`os.stat(path)` 返回 `[stat, errno]`；文件存在时 `stat` 对象带有 `size`、`mtime` 和 `ctime` 字段。不要假定随方案分发的文件一定存在，要显式处理 `null` 和格式错误的行。

用户目录中的文件会遮住共享目录中的同名文件，因此用户可以用自己的文件覆盖一张表，而不用修改共享副本。在 `create()` 中读取并解析一次，把构建好的不可变索引保存在组件闭包里，不要每次按键都重新读文件。`sample/js/radicals.js` 演示读取用户表，`sample/js/aux_lookup_filter.js` 演示先查用户目录、再查共享目录。

`componentData()` 会检查私有目录内的相对路径。自己拼接路径时，应使用固定文件名，或使用校验过的 `<userDataDir>` 相对路径；不要把未经检查的方案配置字符串直接拼到根路径后面。

## 用 `std` 和 `os` 原子替换

`componentData()` 之外的文件，先写入同目录的临时文件，确认写入完整后再重命名覆盖目标：

```js
function writeTextAtomic(path, text) {
    const temporary = `${path}.${os.getpid()}.tmp`;
    const file = std.open(temporary, "wb");
    if (!file) throw new Error(`cannot create ${temporary}`);
    try {
        file.write(text);
    } finally {
        file.close();
    }
    if (std.loadFile(temporary) !== text || os.rename(temporary, path) !== 0) {
        os.remove(temporary);
        throw new Error(`cannot replace ${path}`);
    }
}
```

`std.open` 打开失败时返回 `null`。`os.rename` 成功返回 `0`，失败返回负错误码；失败时删除临时文件。临时文件名里带上进程 ID，避免多个进程共用同一个临时文件。

`componentData().writeText()` 和 `writeBytes()` 已经在组件私有的 `.tmp` 目录里按这套流程写入。数据属于组件时优先使用它们；上面的片段适合用户可见的文件，或者必须放在 `<userDataDir>` 指定路径的缓存。

原子重命名能让读取者看不到写了一半的文件，但它不是跨进程锁，也不保证断电后数据仍然完整：

- 多个进程同时写入时，最后完成写入的一方生效。两个进程同时构建同一份缓存时，两边都可能成功，但结果必须仍然有效。它们无法共享状态时，尽量按分片或写入者拆分文件。
- 写入前先创建父目录。`os.mkdir(path)` 每次只创建一级目录，成功返回 `0`；父目录不存在是正常情况，需要处理。
- `std` 的文件句柄会缓冲写入，要在 `finally` 中关闭，避免写入异常时泄漏句柄。
- 在 Windows 上，目标已存在时 `os.rename` 可能失败。组件自己的文件应使用 `componentData()`，由插件负责替换；手动写文件时要检查返回值并报告或恢复，不能假定 POSIX 行为。
- 程序崩溃可能留下没有被引用的临时文件。出错时要清理，读取时忽略过期的临时文件。

## 可重建的二进制缓存

编译得到的索引只是可选缓存，不是数据源。把它放在组件自己的目录（`componentData`）或 `<userDataDir>` 下的专用路径，在缺失、损坏或过期时重新生成。

缓存头至少要记录：

- 魔数和格式版本；
- 源文件大小和修改时间，或一个计算开销很小的内容哈希；
- 各段的长度和数量，这样能在分配大型 typed array 之前拒绝损坏的输入。

下面用从 `rime` 导入的 `componentData` 和上面的模块举例：先定位一次源文件，用路径、大小和修改时间生成签名，再把编码后的头部和数据存进 `componentData()`：

```js
function locateTable(relative) {
    for (const root of [userDataDir, sharedDataDir]) {
        const path = root + relative;
        const [stat] = os.stat(path);
        if (stat) return { path, stat };
    }
    return null;
}

const cache = componentData(engine, { name: "example.cache" });
const located = locateTable("/lua/example/table.txt");
if (!located) return { /* 没有表 */ };
const source = std.loadFile(located.path);
if (source === null) return { /* stat 之后文件消失了 */ };

const signature =
    `${located.path}\0${located.stat.size}\0${located.stat.mtime}`;
const payload = compileToBytes(source); // 按自己的格式编码得到的 Uint8Array
// encodeCache 把选定的头部和 payload 编码成一个 Uint8Array。
cache.writeBytes("table.bin", encodeCache(signature, payload));
```

实际读取缓存时要先校验边界，再按缓存里的偏移取数据；校验失败就退回源表。`sample/js/input_stats.js` 把损坏的 JSON 分片当作缓存未命中，并在下一次修改时重写；二进制缓存也应这样处理。

可以按四步处理：

1. **加载并校验**头部和源文件签名。
2. 只**读取**当前查询需要的分段；如果整张表都是热点，一次性解码为紧凑的 typed-array 索引。
3. 缓存缺失或校验失败时**回退**到源文本并重建。
4. 构建完成后**原子替换**，让其他进程看到的要么是旧的完整缓存，要么是新的完整缓存。

不要把可变 `Map` 的句柄放进模块顶层状态。不可变表放在单个组件的 `create()` 闭包里，或放在同一引擎组件共享的 `engine.shared` 里；模块级缓存会跨方案和会话泄漏。

## YAML：按结构修改还是按文本修改

组件自己管理 YAML 文档、并且能用解析后的值完成修改时，用 `configFile(file)`。文件不存在时从空配置开始；文件存在但不是合法 YAML 时抛错；只有显式调用 `save()` 才写回。保存会重新序列化配置树，所以注释、键顺序和原有格式不会保留。相对路径只在 `<userDataDir>` 下解析。

有时用户的 `*.custom.yaml` 只需要局部修改，而且必须保留注释；这时可以按文本修改，但范围要窄，结果要能验证：

```js
const path = userDataDir + "/example.custom.yaml";
const before = std.loadFile(path);
if (before === null) throw new Error("missing custom file");

const after = replaceExpectedLine(before);
if (after === null) throw new Error("unexpected file layout");
if (std.loadFile(path) !== before) throw new Error("file changed concurrently");
writeTextAtomic(path, after);
```

不要用正则表达式解析任意 YAML。只匹配一个明确、文档中约定好的行或块，遇到不符合预期的结构就拒绝，校验修改结果，并在替换前重新读取文件，避免悄悄覆盖并发编辑。需要修改任意方案配置时，用 `configFile()` 或让用户通过 Rime 的部署工具修改，比打文本补丁更安全。文本编辑也没有锁，另一个进程仍可能在最后一次重命名前写入。

## 日志与失败处理

目录只读、文件缺失、缓存损坏或其他进程正在写入，都可能让文件操作失败。在文件操作附近捕获错误，用 `console.warn` / `console.error` 记录日志，然后让组件退回到只读或无数据的行为。不要在每次按键时反复记录日志，也不要把缓存未命中变成翻译器异常。
