# Windows ABI: what a plugin cannot link against

English | [简体中文](windows-abi.zh-CN.md)

Most of this does not affect merged Windows builds. The export boundary only
appears when plugin objects link against `rime.lib`, such as a separate test
executable or a plugin built as its own DLL.

The measurements below were taken against librime `1.18.0` with MSVC `14.52`
and MinGW-w64 `16.2`, with a note on what changed in `1.19.0`. Classes listed
as unexported here are still unexported in `1.19.0`. These findings are not
filed upstream yet.

## The DLL export boundary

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

This has two consequences:

- `rime.dll` exports only symbols marked `RIME_DLL`, plus inline members of
  classes marked `RIME_DLL`.
- A merged build (`BUILD_MERGED_PLUGINS=ON`) compiles plugin objects into
  `rime.dll` with `RIME_DLL` empty. No DLL boundary exists, so these link
  failures cannot occur.

A separate DLL or a test that links plugin objects against `rime.lib` crosses
the boundary. Upstream PR [#1243][pr1243] is about the separate-DLL case; it was
open with changes requested when these notes were written. The Windows plugin
loader is still a stub (`plugins/plugins_module.cc` returns an empty path under
`_WIN32`), so external plugins cannot load on Windows today.

On Unix the ABI guard is a build target: `rime-js-windows-abi` checks the test
objects before `rime-js-gear-test` links. Elsewhere, run
`tools/check-windows-abi.sh <librime>/build` when a C++ change touches librime
calls. The pull request template lists it as a checklist item, but it is not a
separate CI job. That is separate from the upstream loader stub blocking
external Windows plugins.

## Link failures we measured

`rime-js-gear-test.exe` links plugin objects and `rime.lib` so it can drive the
components against a real engine. Both toolchains failed with the same eight
missing symbols:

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

After working around those, the link failed differently:

```text
rime.lib(rime.dll) : error LNK2005: rime::Candidate::Candidate(...) already defined in candidate_spec.cc.obj
rime.lib(rime.dll) : error LNK2005: rime::Candidate::~Candidate(void) already defined in candidate_spec.cc.obj
rime.lib(rime.dll) : error LNK2005: rime::Translation::exhausted(void) const already defined in js_translation.cc.obj
```

The plugin objects were compiled with `RIME_DLL` empty, so an inline member of a
class marked `RIME_DLL` also generated a definition in the plugin object while
`rime.dll` exported the same member.

## Other symbols that are missing

librime-lua inherits `TagMatching` and uses the same `Config` setters, so it
needs the same symbols. It has no CI failure because it has no test executable:
`plugins/lua` has no `add_test`, and upstream's Windows job runs
`ctest --test-dir build\test`, which contains only `rime_test`. On Windows it is
also built merged, so nothing crosses the boundary. Other platforms build a
separate plugin, but `RIME_DLL` expands to nothing there.

Checking the undefined librime symbols in `rime-lua-objs` (Release, merged)
against the headers gives a list of likely plugin dependencies:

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

Each declaration has no `RIME_DLL` and an out-of-line definition, so the DLL
does not contain the symbol. This is not a complete audit: matching annotations
to symbols cannot distinguish every overload.

For example, `Config::SetString` exports its `const char*` overload but not
`const string&`. Which one binds depends on the caller's argument type. A first
pass missed `ConfigValue::SetInt`, `ConfigValue::SetString` and
`ConfigMap::Clear` for the same reason, because a nearby declaration with a
similar name was exported.

Most remaining symbols are deep internals that only a binding wrapping
everything touches: `Memory`, `Poet`, `Spans`, `Switcher`, `TableTranslator`,
`UnityTableEncoder`, `ScriptTranslator`, `ReverseLookupDictionary`,
`CommitHistory`, and `Segment`'s own methods. #1243 covers `Segment` and most
`translation.h` classes.

`Spans` is the exception now in use: `Phrase::spans()` and `Spans::vertices()`
are header-inline, and `Candidate::GetGenuineCandidate` is exported, so
`compat/spans.cc` links in both modes without a new export.

## What #1243 leaves out

#1243 marks, among others, `Candidate`, `Segment`, `Ticket(Schema*, ...)` and
the missing `Translation` subclasses, and adds `RIME_IMPORTS` to separately
built plugins through `COMPILE_DEFINITIONS` on the plugin directory.

It does not touch:

- `rime/gear/filter_commons.h` (`TagMatching`)
- `rime/config/config_component.h` and `config_types.h` (setters, iteration)
- `rime/module.h` (`ModuleManager`)
- `rime/composition.h`, `rime/menu.h`, `rime/schema.h`

Those are the gaps this plugin works around. The upstream request is to mark
`TagMatching`, the `Config` and `ConfigValue` accessors and setters,
`ConfigList`/`ConfigMap` iteration, and `ModuleManager` with `RIME_DLL`. The
export mechanism already exists; these are omissions inside it, not a new ABI.

## How this plugin avoids the remaining symbols

- `reverse(name)` opens `ReverseDb` directly at
  `staging_dir/<name>.reverse.bin` and falls back to `prebuilt_data_dir`.
  `ReverseDb`'s constructor, `Load` and `Lookup` are exported, while
  `ReverseLookupDictionary` is not.
- `reverseFile` uses the same class on a shipped file, so it adds no symbol
  either.
- `syncDir` is `sync_dir / user_id` from the public `Deployer` fields.
- Private dictionaries construct a default `Ticket` and fill its public fields
  instead of calling the unexported `Ticket(Schema*, ...)` constructor.
- `applySchema` needs `Schema(const string&)`, which `rime.dll` does not export
  in `1.19.0` either. It works in the merged Windows plugin, which is compiled
  without `RIME_IMPORTS`. A separately linked Windows test gets a clear runtime
  error instead of a link failure.
- The sample test records history with the inherited `list::push_back`, not
  `CommitHistory::Push`.

The plugin also avoids the missing helpers directly:

- reads `<name>/tags` itself instead of inheriting `TagMatching`;
- writes config values through the exported `SetItem`, building a
  `ConfigValue`, instead of the unexported setters;
- walks `ConfigList` by index instead of range-for;
- builds commit-history text from the public list instead of calling
  `CommitHistory::repr()`;
- enumerates `ConfigMap` through the exported `rime_api` iterator
  (`config_begin_map`/`config_next`/`config_end`), which walks the tree inside
  `rime.dll`;
- sets up modules in tests through the `rime_api` C API instead of
  `ModuleManager`.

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

## Why a merged-mode test compiles twice

A plugin test in a merged build is a third configuration that neither upstream
nor #1243 addresses:

- The plugin's objects belong inside `rime.dll`, so they must be compiled
  without `RIME_IMPORTS`.
- The test executable is a separate binary that must import rime, so it needs
  `RIME_IMPORTS`.

One compilation cannot satisfy both. The test therefore links a second object
library compiled with `RIME_IMPORTS` (`rime-js-test-objs` in `CMakeLists.txt`).
It costs one extra compile pass over the plugin sources and makes the Windows
link succeed. The same pattern applies to any merged-mode plugin whose tests
link plugin objects.

## librime 1.19.0 baseline

The plugin keeps its librime calls in `src/compat`. The minimum source baseline
is librime `1.19.0` on every platform and in both build modes.

`1.19.0` is the first release with `Spans::vertices()` and the `ReverseDb`
exports. As a result:

- `candidate.syllables`, `composition.syllables`, `reverse()` and `reverseFile()`
  need no version-dependent path and no extra export request.
- For an external plugin, `1.19.0` exports `ReverseDb`'s constructor, `Load` and
  `Lookup`, so `reverse` and `reverseFile` work; `1.18.0` did not export them.
- `1.19.0` exports `UserDictionary::LookupWords/UpdateEntry/Reload` and
  `Projection::Load/Apply`, so `userDictionary` and `projection` can work.
- Component factories are entered through the virtual `Create(Ticket)`
  interface with a small private schema, not the unexported
  `Create(string, ...)` overloads.

`Schema` is still not exported, so `engine.applySchema` remains available in
the merged build or a newer external build. `ReverseLookupDictionary`, `Memory`,
`UserDb` and `LevelDb` members are still not exported, so those remain optional
or unavailable in an external plugin.

The formal cross-platform baseline is the merged plugin build at `1.19.0`. On
Windows this shares `rime.dll`'s internal symbols, so `applySchema` works even
though `Schema` is not exported.

`dictionary`, `reverse` and `userDictionary` are bound to the component that
opened them. After that component is destroyed, their handles report the
defined lifetime error. An unavailable capability throws a normal script error,
never a silent fallback.

[pr1243]: https://github.com/rime/librime/pull/1243
