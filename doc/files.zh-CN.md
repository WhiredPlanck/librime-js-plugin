# 文件、静态数据与缓存

[English](files.md) | 简体中文

插件的公开接口覆盖结构化数据：`dictionary()`、`reverse()`、`reverseFile()`、`userDictionary()`、`store()`、`componentData()`、`schema()`、`configFile()` 和 `opencc()`。脚本如需读取随方案分发的表文件、维护可重建的缓存，或手动编辑用户 YAML 文件，可以直接使用 quickjs-ng 的 `std` 和 `os` 模块。本文记录这些文件的约定。

脚本属于受信任代码。`std` 和 `os` 没有沙箱；信任边界见[设计说明](design.zh-CN.md)。

## 选择存储方式

| 需求 | 使用 | 说明 |
| --- | --- | --- |
| 少量组件 JSON 状态 | `store(name)` | 全部放在内存，每次修改重写一个文件 |
| 组件自己的表、分片或导出文件 | `componentData(engine, { name, scope })` | 使用 `js-data/` 下的相对路径；按文件原子替换；不参与同步 |
| 随方案分发的静态数据 | `dictionary()`、`reverse()`、`reverseFile()` 或 `std.loadFile()` | 脚本只读；先查 `<userDataDir>`，再查 `<sharedDataDir>` |
| 可重建的二进制/索引缓存，或用户可见文件 | `<userDataDir>` 下的 `std` / `os` 用法 | 路径检查、临时文件、恢复都由你负责；没有跨进程锁 |
| 需要 Rime 同步的学习数据 | `userDictionary()` | userdb 格式、合并规则和学习事务由 Rime 管理 |
| 语义化读写组件 YAML | `configFile(file)` | 读写结构化值，需显式 `save()`；注释和格式可能改变 |
| 以文本方式修改用户 YAML | `std.loadFile()` + 原子替换 | 仅在必须保留注释或格式时使用，修改范围要窄 |

不要写入 `<sharedDataDir>` 或 Rime 程序安装目录中的文件。属于某个组件的文件优先用 `componentData()`；需要用户可见、可离线预编译或被多个组件共享时，再用 `std` 写到 `<userDataDir>`。`componentData()` 不参与 Rime 用户词典同步，`userDictionary()` 也不是通用键值存储；详见[移植现有组件](porting.zh-CN.md#数据与状态)。

### 需要同步的数据应放进用户词典

数据是学习词条或类似词条的记录、并且需要跟随用户跨设备时，应建模为用户词典条目，而不是 JSON 文件。在 `create()` 中打开专门的用户词典句柄，用 `learn({ text, customCode }, commits)` 添加记录，用 `lookup(code, { predictive, limit })` 读取。使用单独的词典名（例如 `userDictionary("predict")`）可以把预测记录和方案主学习词典分开。让 Rime 通过 `userDictionary().candidate(spec)` 学习输出的候选项，则可以让学习仍发生在正常的组合事务中。

`.userdb` 的格式和同步合并规则由 Rime 管理；合并并不等同于“最后原子重命名的文件胜出”。设计 `text`、`customCode` 和提交次数时，要保证两台设备合并后的结果仍然有意义，不要把任意配置数据塞进词典条目。`componentData()` 文件不会被 Rime 同步；确实需要同步时，组件必须自己实现协议。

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

`std.loadFile(path)` 返回 UTF-8 文本，文件不存在时返回 `null`。需要 `Uint8Array` 时使用 `std.loadFile(path, { binary: true })`，需要增量读取时使用 `std.open(path, "rb")`。`os.stat(path)` 返回 `[stat, errno]`；文件存在时 stat 对象带有 `size`、`mtime` 和 `ctime` 字段。不要假设随方案分发的文件一定存在，应显式处理 `null` 和格式错误的行。

用户目录会遮蔽共享目录，因此可以在不修改共享副本的情况下用用户文件覆盖一张表。在 `create()` 中解析一次文件，把生成的不可变索引保存在组件闭包里；不要在每次按键时读取文件。`sample/js/radicals.js` 演示读取用户表，`sample/js/aux_lookup_filter.js` 演示先查用户目录、再查共享目录。

`componentData()` 已经会检查私有目录内的相对路径。自行拼接路径时，应使用固定文件名或经过校验的 `userDataDir` 下相对路径，不要把未检查的方案配置字符串直接拼到根路径后面。

## 用 `std` 和 `os` 原子替换

对于 `componentData()` 之外的文件，先写入同目录临时文件，确认写入完整，再重命名覆盖目标：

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

`std.open` 打开失败时返回 `null`。`os.rename` 成功返回 `0`，失败返回负错误码；失败时应删除临时文件。临时文件名包含进程 ID，避免多个进程共用同一个临时文件。

`componentData().writeText()` 和 `writeBytes()` 已经会在组件私有 `.tmp` 目录中对组件文件执行这套流程；数据属于组件时优先使用它们。上面的片段适用于用户可见文件，或确实需要放在 `<userDataDir>` 指定路径的缓存。

原子重命名可以避免读取者看到写了一半的文件，但它不是跨进程锁，也不保证断电后的持久性：

- 多个写入者并发时是最后写入者胜出。两个进程同时构建同一缓存时，两边都可能成功；结果仍必须有效。无法共享状态时，优先按分片或写入者拆分文件。
- 写入前先创建父目录。`os.mkdir(path)` 一次只创建一级目录，成功返回 `0`；父目录缺失属于正常失败，应处理。
- `std` 文件句柄会缓冲写入；应在 `finally` 中关闭，避免打开或写入失败时泄漏句柄。
- 在 Windows 上，目标已存在时 `os.rename` 可能失败。组件自己的文件应使用 `componentData()`，由插件处理替换；手动写文件时要检查返回值并报告或恢复，不能假定 POSIX 行为。
- 崩溃可能留下没有引用的临时文件。出错时清理，读取时忽略过期的临时文件。

## 可重建的二进制缓存

编译后的索引是可选状态，不是数据源。将它放在组件自己的目录（`componentData`）或 `<userDataDir>` 下的专用路径，并在缺失、损坏或过期时重建。

可靠的缓存头至少应记录：

- 魔数和格式版本；
- 源文件的字节数和修改时间，或开销很小的内容哈希；
- 每个分段的长度和数量，以便在分配大型 typed array 前拒绝损坏输入。

例如，从 `rime` 导入 `componentData` 并使用上面的模块，先定位一次源文件，用其路径、字节数和修改时间作为签名，再把编码后的头部和数据写入 `componentData()`：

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

真正的读取实现必须先校验边界，再使用缓存文件中的偏移；校验失败时回退到源表。`sample/js/input_stats.js` 演示了把损坏的 JSON 分片当作缓存未命中、并在下一次修改时重写；二进制缓存也应采用同样原则。

建议把流程分成四步：

1. **加载并校验**头部和源签名。
2. 只**读取**当前查询需要的分段；如果整张表都是热点，一次性解码为紧凑的 typed-array 索引。
3. 缓存缺失或校验失败时**回退**到源文本并重建。
4. 构建完成后**原子替换**，让其他进程只能看到旧的完整缓存或新的完整缓存。

不要把可变 `Map` 的句柄放进模块顶层状态。不可变表放在单个组件的 `create()` 闭包中，或放在同引擎组件共享的 `engine.shared` 中；模块级缓存会跨方案和会话泄漏。

## YAML：语义编辑与文本编辑

组件自己拥有 YAML 文档、并且能用解析后的值完成修改时，使用 `configFile(file)`。文件不存在时会以空配置开始，已有文件是非法 YAML 时抛错；只有显式调用 `save()` 才写回。保存会序列化配置树，因此不会保留注释、键顺序和原始格式。相对路径只在 `<userDataDir>` 下解析。

对用户的 `*.custom.yaml`，有时只能做保留注释的文本修改。修改范围要窄，并且结果可验证：

```js
const path = userDataDir + "/example.custom.yaml";
const before = std.loadFile(path);
if (before === null) throw new Error("missing custom file");

const after = replaceExpectedLine(before);
if (after === null) throw new Error("unexpected file layout");
if (std.loadFile(path) !== before) throw new Error("file changed concurrently");
writeTextAtomic(path, after);
```

不要用正则表达式解析任意 YAML。只匹配一个明确且有文档说明的行或块，遇到预期之外的结构就拒绝，验证结果，并在替换前重新读取文件，避免静默覆盖其他编辑者的修改。要修改任意方案配置时，使用 `configFile()` 或让用户通过 Rime 的部署工具修改，比文本补丁更安全。文本修改同样没有锁，其他进程仍可能在最后一次重命名前并发写入。

## 日志与失败处理

文件访问可能因为目录只读、文件缺失、缓存损坏或其他进程正在写入而失败。在文件操作附近捕获错误，用 `console.warn` / `console.error` 记录，并让组件回退到只读或无数据行为。不要在每次按键时重复记录日志，也不要把缓存未命中变成翻译器异常。
