# Windows ABI: what a plugin cannot link against

These notes were collected while adding a Windows CI job. They are kept here so
the findings are not lost; they are not filed upstream yet.

Everything was measured against librime 1.18.0 with MSVC 14.52 and MinGW-w64
16.2, and reproduced on GitHub Actions (`windows-latest`, `windows-11-arm`).

## The boundary

`rime_api.h` defines the export macro only on Windows:

```c
#if defined(_WIN32)
#if defined(RIME_EXPORTS)      /* building rime.dll */
#define RIME_DLL __declspec(dllexport)
#elif defined(RIME_IMPORTS)    /* using rime.dll  */
#define RIME_DLL __declspec(dllimport)
#else                          /* static         */
#define RIME_DLL
#endif
#else
#define RIME_DLL
#endif
```

Two consequences decide everything:

- `rime.dll` exports **only** symbols marked `RIME_DLL`, plus inline members of
  a class marked `RIME_DLL`.
- In a **merged** build (`BUILD_MERGED_PLUGINS=ON`, the default on Windows),
  plugin objects are compiled into `rime.dll` with `RIME_DLL` empty. No boundary
  exists, so nothing can fail to link.

A Windows plugin is therefore safe while it is merged. The boundary appears
when something links plugin objects **against `rime.lib`**: a plugin with its
own test executable, or a plugin built as a separate DLL.

Upstream PR [#1243][pr1243] is about the separate-DLL case. The Windows plugin
loader is still a stub (`plugins/plugins_module.cc` returns an empty path under
`_WIN32`), so nothing loads external plugins on Windows today.

[pr1243]: https://github.com/rime/librime/pull/1243

## What failed to link

`rime-js-gear-test.exe` links the plugin's objects plus `rime.lib`, because it
drives the components against a real engine. Both toolchains failed with the
same eight symbols:

| Symbol | Declared in |
| --- | --- |
| `rime::TagMatching::TagMatching(const Ticket&)` | `rime/gear/filter_commons.h` |
| `rime::TagMatching::TagsMatch(Segment*)` | `rime/gear/filter_commons.h` |
| `rime::Config::SetBool(const string&, bool)` | `rime/config/config_component.h` |
| `rime::Config::SetDouble(const string&, double)` | `rime/config/config_component.h` |
| `rime::Config::SetString(const string&, const string&)` | `rime/config/config_component.h` |
| `rime::ModuleManager::instance()` | `rime/module.h` |
| `rime::ModuleManager::Find(const string&)` | `rime/module.h` |
| `rime::ModuleManager::LoadModule(RimeModule*)` | `rime/module.h` |

After those were worked around, the link failed differently:

```
rime.lib(rime.dll) : error LNK2005: rime::Candidate::Candidate(...) already defined in candidate_spec.cc.obj
rime.lib(rime.dll) : error LNK2005: rime::Candidate::~Candidate(void) already defined in candidate_spec.cc.obj
rime.lib(rime.dll) : error LNK2005: rime::Translation::exhausted(void) const already defined in js_translation.cc.obj
```

The plugin's own copy was compiled with `RIME_DLL` empty, so an inline member of
a class marked `RIME_DLL` (and therefore exported by `rime.dll`) was also
emitted as a definition in the plugin's object.

## What librime-lua needs

`librime-lua` inherits `TagMatching` and uses `Config::SetBool`, `SetDouble` and
`SetString` exactly as this plugin did, so it needs the same symbols. It has no
CI failure because it has **no test executable**: `plugins/lua` has no
`add_test`, and upstream's Windows job runs `ctest --test-dir build\test`, which
contains only `rime_test`. On Windows the plugin is also built merged (`build.bat`
does not turn `BUILD_MERGED_PLUGINS` off), so none of it crosses the boundary. On
other platforms it is built as a separate plugin, but `RIME_DLL` expands to
nothing there, so no symbols are hidden.

Undefined librime symbols in `rime-lua-objs` (Release, merged) list what a
separately linked plugin or test would have to import. The ones a plugin is
likely to reach, each confirmed against the header:

| Header | Not exported |
| --- | --- |
| `rime/gear/filter_commons.h` | whole `TagMatching` |
| `rime/config/config_component.h` | `Config::GetItem`, `GetValue`, `SetBool`, `SetDouble`, `SetString(const string&, const string&)` |
| `rime/config/config_types.h` | `ConfigValue::GetBool`, `GetDouble`, `SetBool`, `SetInt`, `SetDouble`, `SetString` (both overloads); `ConfigList::Insert`, `Resize`, `begin`, `end`; `ConfigMap::Clear`, `begin`, `end` |
| `rime/composition.h` | `Composition::HasFinishedComposition`, `GetPrompt` |
| `rime/menu.h` | whole `Menu` |
| `rime/schema.h` | `Schema::Schema()`, `Schema::Schema(const string&)` |
| `rime/deployer.h` | `Deployer::user_data_sync_dir()` |
| `rime/dict/reverse_lookup_dictionary.h` | `ReverseLookupDictionary::Load/ReverseLookup/LookupStems` |
| `rime/ticket.h` | `Ticket::Ticket(Schema*, const string&)` |
| `rime/commit_history.h` | `CommitHistory::Push` |
| `rime/module.h` | whole `ModuleManager` |

Each listed declaration has no `RIME_DLL` and an out-of-line definition, so the
symbol is absent from the DLL. The list is not a complete audit, because
matching annotations to symbols cannot tell overloads apart. `Config::SetString`
has an exported `const char*` overload and an unexported `const string&` one,
which breaks only when a call site's argument type changes. A first pass missed
`ConfigValue::SetInt`, `ConfigValue::SetString` and `ConfigMap::Clear` the same
way, because a similarly named declaration nearby is exported.

Most of the rest are deep internals that only a binding which wraps everything
touches: `Memory`, `Poet`, `Spans`, `Switcher`, `TableTranslator`,
`UnityTableEncoder`, `ScriptTranslator`, `ReverseLookupDictionary`,
`CommitHistory`, and `Segment`'s own methods. `Segment` and most
`translation.h` classes are covered by #1243.

## What #1243 leaves out

[#1243][pr1243] (open, with changes requested) marks, among others, `Candidate`,
`Segment`, `Ticket(Schema*, ...)` and the missing `Translation` subclasses, and
adds `RIME_IMPORTS` to separately built plugins through `COMPILE_DEFINITIONS` on
the plugin directory.

It does not touch:

- `rime/gear/filter_commons.h` (`TagMatching`)
- `rime/config/config_component.h` and `config_types.h` (setters, iteration)
- `rime/module.h` (`ModuleManager`)
- `rime/composition.h`, `rime/menu.h`, `rime/schema.h`

Those are the gaps this plugin works around.

## How this plugin avoids the remaining symbols

- `reverse(name)` opens `ReverseDb` directly at `staging_dir/<name>.reverse.bin`
  and falls back to `prebuilt_data_dir`; `ReverseDb`'s constructor, `Load` and
  `Lookup` are exported, while `ReverseLookupDictionary` is not. `reverseFile`
  uses the same class on a shipped file, so it adds no symbol either.
- `syncDir` is `sync_dir / user_id` from the public `Deployer` fields.
- The private dictionaries build a default `Ticket` and fill its public fields,
  instead of calling the unexported `Ticket(Schema*, ...)` constructor.
- `applySchema` needs `Schema(const string&)`, which rime.dll does not export at
  1.18. It is available in the merged Windows plugin, which is compiled without
  `RIME_IMPORTS`; a separately linked Windows test gets a clear runtime error
  instead of a link failure.
- The sample test records history with the inherited `list::push_back`, not
  `CommitHistory::Push`.

## The local guard

`tools/windows-abi-check.py` reads the undefined `rime::` references in the
plugin's test objects and compares their class/method names with
`tools/windows-exports.txt`, a manifest taken from a Windows `rime.dll`. The
CMake target `rime-js-windows-abi` runs it before `rime-js-gear-test` links on
Unix, so a call to an unexported member fails the local build instead of
waiting for the Windows job:

```console
cmake --build build --target rime-js-windows-abi
```

The manifest is generated, not hand-written:

```console
tools/windows-abi-check.py --write-exports rime.dll
```

Regenerate it when the librime build used by CI changes. The script also has
two explicit checks the name manifest cannot express: the `Ticket(Schema*, ...)`
overload and `Config::SetString(path, std::string)`. `Schema::Schema` is the one
intentional allowance: the Linux object contains the merged-build arm, while
the separately linked Windows test compiles only the guarded error path.

This is a guard, not a proof. It sees class/method names and the two overloads
above; a new unexported overload with an already-exported name still needs the
Windows job. Keep the Windows job required, and do not push feature work
straight to the protected branch.

## The merged-mode test problem

A plugin test in a merged build is a third configuration that neither upstream
nor #1243 addresses. The plugin's objects belong inside `rime.dll`, so they must
be compiled **without** `RIME_IMPORTS`; the test executable is a separate binary
that must **import** rime, so it needs `RIME_IMPORTS`.

One compilation cannot be both. Here the test links a second object library
compiled with `RIME_IMPORTS` (`rime-js-test-objs` in `CMakeLists.txt`). It costs
one extra compile pass of the plugin's sources and is what makes the Windows
link succeed. The pattern applies to any merged-mode plugin that wants tests
linking plugin objects.

## Upstream gap

On Windows, `rime.dll` exports only `RIME_DLL`-marked symbols, but the helpers a
plugin is meant to use are partly unmarked:

- `TagMatching` has no `RIME_DLL` at all, although every built-in filter
  inherits it and plugins are expected to do the same.
- `Config`'s setters are inconsistent: `SetInt` is exported, while `SetBool`,
  `SetDouble` and `SetString(const string&)` are not. The `const char*` overload
  of `SetString` is exported while the `std::string` one is not, so which one
  binds depends on the caller's argument type.
- `ConfigValue` exports `GetInt`/`GetString` but not `GetBool`/`GetDouble` nor
  any setter.
- `ConfigList` and `ConfigMap` export element access and mutation but not
  `begin()`/`end()`, so range-for does not link.
- `ModuleManager` is not exported, so a test cannot register the plugin's module
  the way rime does.

#1243 completes the export set for the classes a plugin derives from, but not
for these helpers. The request is to mark `TagMatching`, the `Config` and
`ConfigValue` accessors and setters, `ConfigList`/`ConfigMap` iteration, and
`ModuleManager` with `RIME_DLL`. The export set already exists for this purpose;
these are omissions inside it, not new ABI.

## The 1.18.0 compatibility baseline

The plugin now keeps its librime calls in `src/compat`. The minimum source
baseline is **librime 1.18.0**. The formal cross-platform baseline is the
**merged plugin build** at 1.18.0: Windows builds merged by default, so the
plugin shares `rime.dll`'s internal symbols and `applySchema` works even though
1.18.0 does not export `Schema`.

For an external plugin:

- 1.18.0 exports `UserDictionary::LookupWords/UpdateEntry/Reload` and
  `Projection::Load/Apply`, so `userDictionary` and `projection` can work;
- the component factories are entered through the virtual `Create(Ticket)`
  interface with a small private schema, not the unexported
  `Create(string, ...)` overloads;
- `Schema` is exported only after 1.18.0 (`eac2a8ad`), so `engine.applySchema`
  is a capability of the merged build or a newer external build;
- `ReverseLookupDictionary` methods, `Memory`, `UserDb` and `LevelDb` are not
  exported, so those remain optional or unavailable in an external plugin.

`dictionary`, `reverse` and `userDictionary` are bound to the component that
opened them; after the component is destroyed their handles report the defined
lifetime error. A capability that is not available throws a normal script
error, never a silent fallback.

## What this plugin does instead

None of this is required for the plugin to work on Windows, because Windows
builds are merged. The plugin avoids the gaps rather than depending on them:

- reads `<name>/tags` itself instead of inheriting `TagMatching`;
- writes config values through the exported `SetItem`, building a
  `ConfigValue`, instead of the unexported setters;
- walks `ConfigList` by index instead of range-for;
- builds commit-history text from the public list instead of calling the
  unexported `CommitHistory::repr()`;
- enumerates a `ConfigMap` through the exported `rime_api` iterator
  (`config_begin_map`/`config_next`/`config_end`), which walks the tree inside
  `rime.dll`, instead of `ConfigMap::begin`/`end`;
- sets up modules in tests through the `rime_api` C API instead of
  `ModuleManager`.
