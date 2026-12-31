# Files, static data and caches

English | [简体中文](files.zh-CN.md)

The plugin contract covers structured data: `dictionary()`, `reverse()`,
`reverseFile()`, `userDictionary()`, `store()`, `componentData()`,
`schema()`, `configFile()` and `opencc()`. Scripts that need to read a
distributed table, maintain a rebuildable cache or edit a user YAML file by
hand use quickjs-ng's `std` and `os` modules directly. This guide covers the
conventions for those files.

Scripts are trusted code. `std` and `os` are not sandboxed; see
[Design notes](design.md) for the trust boundary.

## Choose the right storage

| Need | Use | Notes |
| --- | --- | --- |
| Small component JSON state | `store(name)` | Kept in memory and rewritten as one file on each change |
| Component-owned tables, shards or exports | `componentData(engine, { name, scope })` | Relative paths under `js-data/`; per-file atomic replacement; not synced |
| Static data shipped with the schema | `dictionary()`, `reverse()`, `reverseFile()` or `std.loadFile()` | Read-only for scripts; look in `<userDataDir>` then `<sharedDataDir>` |
| Rebuildable binary/index cache or a user-facing file | `std` / `os` under `<userDataDir>` | You own the path checks, temp file and recovery; no cross-process lock |
| Learned words that Rime should sync | `userDictionary()` | Rime owns the userdb format, merge rules and learning transaction |
| Component YAML edited semantically | `configFile(file)` | Structured values and explicit `save()`; comments and formatting may change |
| User YAML edited as text | `std.loadFile()` + atomic replace | Only when comments or formatting must be preserved; keep the edit narrow |

Do not write to `<sharedDataDir>` or to files under the Rime program
installation. Use `componentData()` for files that belong to one component;
use `<userDataDir>` with `std` when the file must be user-visible,
precompiled offline, or shared by several components. `componentData()` is
not part of Rime user-dictionary sync, and `userDictionary()` is not a
general key-value store; see [Porting existing components](porting.md#data-and-state).

### Synced data belongs in user dictionaries

When the data is learned words or word-like records that should follow the
user across devices, model it as user-dictionary entries instead of JSON files.
Open a dedicated user dictionary handle in `create()`, use `learn({ text,
customCode }, commits)` to add a record and `lookup(code, { predictive, limit })`
to read it back. A separate name such as `userDictionary("predict")` keeps
prediction history apart from the schema's main learning dictionary. Letting
Rime learn an emitted candidate through `userDictionary().candidate(spec)` keeps
learning in the normal composition transaction.

Rime owns the `.userdb` format and its sync merge rules; merging is not simply
"last atomically renamed file wins". Design `text`, `customCode` and commit
counts so the merge result is meaningful on two devices, and keep arbitrary
configuration blobs out of dictionary entries. `componentData()` files are not
synchronised by Rime; if they ever need sync, the component must implement its
own protocol.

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

`std.loadFile(path)` returns UTF-8 text or `null` when the file is absent.
Use `std.loadFile(path, { binary: true })` for a `Uint8Array`, and
`std.open(path, "rb")` for incremental reads. `os.stat(path)` returns
`[stat, errno]`;
the stat object has `size`, `mtime` and `ctime` fields when the file exists.
Check `null` and malformed rows explicitly instead of assuming a distributed
file exists.

The user directory shadows the shared directory. A user override can therefore
replace a table without modifying the shared copy. Parse the file once in
`create()` and keep the resulting immutable index in the component closure; do
not read it from every keypress. `sample/js/radicals.js` shows a lazily parsed
user table; `sample/js/aux_lookup_filter.js` shows a user-then-shared lookup.

`componentData()` already enforces relative paths inside its private directory.
When you build paths yourself, use a fixed filename or a validated relative
name under `userDataDir`, never concatenate an unchecked scheme string with a
root path.

## Atomic replacement with `std` and `os`

For files outside `componentData()`, write to a temporary file in the same
directory, verify the write, and rename it over the target:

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

`componentData().writeText()` and `writeBytes()` already perform this pattern
in the component's private `.tmp` directory; prefer them when the data belongs
to the component. The snippet above is for user-facing files or caches that
must live at a deliberate path under `<userDataDir>`.

Atomic rename prevents a reader from seeing a half-written file, but it is
not a cross-process lock or a full durability guarantee:

- Concurrent writers are last-writer-wins. If two processes build the same
  cache, both can succeed; the result must still be valid. Prefer separate
  files per shard or writer when they cannot share state.
- Create parent directories before writing. `os.mkdir(path)` creates one
  directory at a time and returns `0` on success; a missing parent is a normal
  failure to handle.
- `std` file handles buffer writes; close them in `finally` so a failed open or
  write cannot leak a handle.
- On Windows, `os.rename` may fail when the target already exists. For
  component-owned files use `componentData()`, which handles replacement
  through the plugin; for manual files check the rename result and report or
  recover rather than assuming POSIX behavior.
- A crash can leave an unreferenced temporary file. Clean up on error and
  ignore stale temporary files on read.

## Rebuildable binary caches

A compiled index is optional state, not the source of truth. Store it under a
component-owned directory (`componentData`) or a dedicated path under
`<userDataDir>`, and rebuild it whenever it is missing, malformed or stale.

A robust cache header records at least:

- a magic number and format version;
- the source file size and modification time, or a cheap content hash;
- the lengths and counts of every section, so malformed input is rejected
  before allocating a large typed array.

For example, with `componentData` imported from `rime` and the modules above,
locate the source once, use its path, size and modification time as a
signature, and store your encoded header and payload under `componentData()`:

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

A real reader must validate bounds before using offsets from a cache file and
fall back to the source table when validation fails. `sample/js/input_stats.js`
shows a JSON shard reader that treats malformed data as a cache miss and
rewrites it on the next change; use the same principle for binary caches.

A useful split is:

1. **Load and validate** the header and source signature.
2. **Read** only the sections needed by the current query, or decode into a
   compact typed-array index once if the whole table is hot.
3. **Fall back** to reading the source text and rebuilding when the cache is
   absent or rejected.
4. **Replace atomically** after building so another process sees either the old
   valid cache or the new one.

Do not cache a handle to a mutable `Map` in module top-level state. Put
immutable tables in the `create()` closure for one component, or in
`engine.shared` for components of the same engine; module-level caches leak
across schemas and sessions.

## YAML: semantic editing versus text editing

Use `configFile(file)` when your component owns a YAML document and can work
with parsed values. It loads a missing file as an empty config, throws on
malformed YAML, and writes only on explicit `save()`. Saving serialises the
config tree, so comments, key order and formatting are not preserved. Relative
paths resolve under `<userDataDir>` only.

For a user's `*.custom.yaml`, a comment-preserving text edit is sometimes the
only acceptable change. Keep it narrow and verifiable:

```js
const path = userDataDir + "/example.custom.yaml";
const before = std.loadFile(path);
if (before === null) throw new Error("missing custom file");

const after = replaceExpectedLine(before);
if (after === null) throw new Error("unexpected file layout");
if (std.loadFile(path) !== before) throw new Error("file changed concurrently");
writeTextAtomic(path, after);
```

Do not attempt to parse arbitrary YAML with regular expressions. Match a
specific, documented line or block, refuse unexpected structure, verify the
result, and read the file again before replacing it so a concurrent editor is
not silently overwritten. If you need to change arbitrary schema settings,
`configFile()` or asking the user to edit through Rime's deployment tools is
safer than patching text. Text editing has no lock either; another process can
still race with the final rename.

## Logging and failure

File access can fail because a directory is read-only, a file is absent, a
cache is corrupt or another process is writing. Catch the error near the file
operation, log with `console.warn`/`console.error`, and continue with the
component's read-only or no-data behaviour. Do not log on every keystroke or
turn a cache miss into a translator exception.
