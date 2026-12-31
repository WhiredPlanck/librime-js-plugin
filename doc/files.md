# Files, static data and caches

English | [简体中文](files.zh-CN.md)

The plugin exposes most structured data through `dictionary()`, `reverse()`,
`reverseFile()`, `userDictionary()`, `store()`, `componentData()`, `schema()`,
`configFile()` and `opencc()`. When a script needs to read a table shipped with
a schema, maintain a rebuildable cache or edit a user YAML file by hand, it can
use quickjs-ng's `std` and `os` modules directly. This guide covers how to
handle those files.

Scripts are trusted code; `std` and `os` have no sandbox. See
[Design notes](design.md) for the trust boundary.

## Choose the right storage

| Need | Use | Notes |
| --- | --- | --- |
| Small component JSON state | `store(name)` | Kept in memory and rewritten as one file on each change |
| Component-owned tables, shards or exports | `componentData(engine, { name, scope })` | Relative paths under `js-data/`; per-file atomic replacement; not part of Rime user-dictionary sync |
| Static data shipped with the schema | `dictionary()`, `reverse()`, `reverseFile()` or `std.loadFile()` | Read-only for scripts; look in `<userDataDir>` then `<sharedDataDir>` |
| Rebuildable binary/index cache or a user-facing file | `std` / `os` under `<userDataDir>` | You own the path checks, temp file and recovery; no cross-process lock |
| Learned data that should follow the user through sync | `userDictionary()` | Rime owns the userdb format, merge rules and learning transaction |
| Component YAML edited by structure | `configFile(file)` | Structured values and explicit `save()`; comments and formatting may change |
| User YAML edited as text | `std.loadFile()` + atomic replace | Only when comments or formatting must be preserved; keep the edit narrow |

Do not write to `<sharedDataDir>` or to files under the Rime program
installation. Put files that belong to one component in `componentData()`. Use
`std` under `<userDataDir>` when a file must be user-visible, precompiled
offline or shared by several components. `componentData()` is not part of Rime
user-dictionary sync, and `userDictionary()` is not a general key-value store;
see [Porting existing components](porting.md#data-and-state).

### Synced data belongs in user dictionaries

When the data is learned words or word-like records that should follow the user
across devices, model it as user-dictionary entries instead of JSON files. Open
a dedicated user-dictionary handle in `create()`, add records with
`learn({ text, customCode }, commits)` and read them back with
`lookup(code, { predictive, limit })`. A separate name such as
`userDictionary("predict")` keeps prediction history apart from the schema's
main learning dictionary. If you let Rime learn an emitted candidate through
`userDictionary().candidate(spec)`, learning stays in the normal composition
transaction.

Rime owns the `.userdb` format and its sync merge rules; merging does not simply
mean "the last atomically renamed file wins". Choose `text`, `customCode` and
commit counts so merged results still make sense on two devices, and keep
arbitrary configuration data out of dictionary entries. `componentData()` files
are not synced by Rime; if they need sync, the component has to implement its own
protocol.

## Paths and static tables

Import the modules explicitly and use the paths exported by `rime`:

```js
import * as std from "std";
import * as os from "os";
import { userDataDir, sharedDataDir } from "rime";

function readTable(relative) {
    // Config values are trusted, but still reject accidental escapes and
    // ambiguous paths before joining them.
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

`std.loadFile(path)` returns UTF-8 text, or `null` when the file is absent. Use
`std.loadFile(path, { binary: true })` for a `Uint8Array`, and
`std.open(path, "rb")` for incremental reads. `os.stat(path)` returns
`[stat, errno]`; when the file exists, `stat` has `size`, `mtime` and `ctime`
fields. Do not assume a distributed file exists: handle `null` and malformed
rows explicitly.

A file in the user directory shadows the same file in the shared directory, so a
user override can replace a table without modifying the shared copy. Read and
parse the file once in `create()`, then keep the immutable index in the
component closure; do not reread it on every keypress. `sample/js/radicals.js`
shows a user table read lazily, and `sample/js/aux_lookup_filter.js` shows a
user-then-shared lookup.

`componentData()` enforces relative paths inside its private directory. When
you build paths yourself, use a fixed file name or a checked relative path under
`<userDataDir>`; never append an unchecked schema setting directly to a root.

## Atomic replacement with `std` and `os`

For files outside `componentData()`, write a temporary file in the same
directory, verify the contents, then rename it over the target:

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

`std.open` returns `null` when it cannot open the file. `os.rename` returns
`0` on success and a negative error code on failure; remove the temporary file
when it fails. The temporary name includes the process id so concurrent
processes do not share a scratch file.

`componentData().writeText()` and `writeBytes()` already use this pattern in
the component's private `.tmp` directory; prefer them when the data belongs to
the component. The snippet above is for user-visible files, or caches that must
live at a specific path under `<userDataDir>`.

Atomic rename prevents a reader from seeing a half-written file, but it is
not a cross-process lock or a full durability guarantee:

- When concurrent writers finish, the last one wins. If two processes build
  the same cache, both can succeed; the result must still be valid. When they
  cannot share state, prefer separate files per shard or writer.
- Create parent directories before writing. `os.mkdir(path)` creates one
  directory at a time and returns `0` on success; a missing parent is a normal
  failure to handle.
- `std` file handles buffer writes; close them in `finally` so an exception
  while writing does not leak the handle.
- On Windows, `os.rename` may fail when the target already exists. Use
  `componentData()` for component-owned files, since the plugin handles
  replacement; for manual files, check the rename result and report or recover
  instead of assuming POSIX behavior.
- A crash can leave an unreferenced temporary file. Clean up on error and
  ignore stale temporary files on read.

## Rebuildable binary caches

A compiled index is optional cache data, not the source of truth. Keep it in a
component-owned directory (`componentData`) or a dedicated path under
`<userDataDir>`, and rebuild it when it is missing, malformed or stale.

A cache header should record at least:

- a magic number and format version;
- the source file size and modification time, or a cheap content hash;
- the lengths and counts of every section, so malformed input is rejected
  before allocating a large typed array.

For example, using `componentData` imported from `rime` and the modules above,
locate the source once, derive a signature from its path, size and modification
time, then write an encoded header and payload to `componentData()`:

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
if (!located) return { /* no table */ };
const source = std.loadFile(located.path);
if (source === null) return { /* disappeared after stat */ };

const signature =
    `${located.path}\0${located.stat.size}\0${located.stat.mtime}`;
const payload = compileToBytes(source); // your own Uint8Array encoding
// encodeCache writes your chosen header followed by the payload.
cache.writeBytes("table.bin", encodeCache(signature, payload));
```

A real reader must validate bounds before using offsets from a cache file, and
fall back to the source table when validation fails. `sample/js/input_stats.js`
treats malformed JSON shards as a cache miss and rewrites them on the next
change; use the same principle for binary caches.

A useful flow has four steps:

1. **Load and validate** the header and source signature.
2. **Read** only the sections needed by the current query, or decode into a
   compact typed-array index once if the whole table is hot.
3. **Fall back** to reading the source text and rebuilding when the cache is
   absent or rejected.
4. **Replace atomically** after building so another process sees either the old
   valid cache or the new one.

Do not keep a mutable `Map` handle in module top-level state. Put immutable
tables in the `create()` closure of one component, or in `engine.shared` for
components of the same engine; module-level caches leak across schemas and
sessions.

## YAML: semantic editing versus text editing

Use `configFile(file)` when your component owns a YAML document and can make
changes from parsed values. It starts from an empty config when the file is
missing, throws when an existing file is malformed YAML, and writes only on an
explicit `save()`. Saving serialises the config tree, so comments, key order and
formatting are not preserved. Relative paths resolve only under `<userDataDir>`.

For a user's `*.custom.yaml`, sometimes the only acceptable change is a narrow
text edit that preserves comments. Keep it small and verifiable:

```js
const path = userDataDir + "/example.custom.yaml";
const before = std.loadFile(path);
if (before === null) throw new Error("missing custom file");

const after = replaceExpectedLine(before);
if (after === null) throw new Error("unexpected file layout");
if (std.loadFile(path) !== before) throw new Error("file changed concurrently");
writeTextAtomic(path, after);
```

Do not parse arbitrary YAML with regular expressions. Match one specific,
documented line or block, reject unexpected structure, verify the result, and
reread the file before replacing it so a concurrent edit is not silently
overwritten. If you need to change arbitrary schema settings, `configFile()` or
having the user edit through Rime's deployment tools is safer than patching
text. Text edits have no lock either; another process can still write before
the final rename.

## Logging and failure

File operations can fail because a directory is read-only, a file is missing, a
cache is corrupt or another process is writing. Catch the error near the file
operation, log it with `console.warn`/`console.error`, and fall back to the
component's read-only or no-data behaviour. Do not log on every keystroke or
turn a cache miss into a translator exception.
