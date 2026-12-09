# Windows ABI: librime symbol limits

English | [简体中文](windows-abi.zh-CN.md)

Windows builds normally use the merged plugin configuration
(`BUILD_MERGED_PLUGINS=ON`). Plugin objects are compiled into `rime.dll`, so
there is no DLL symbol boundary and no link failure. A separate plugin DLL or a
test that links plugin objects against `rime.lib` does cross that boundary.

Rime's Windows external-plugin loader is not available yet. The Windows
plugin therefore works only as a merged build; external-plugin capabilities do
not apply there yet.

## The export rule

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

`rime.dll` exports only symbols marked `RIME_DLL` and inline members of classes
marked `RIME_DLL`. A merged build compiles plugin objects without
`RIME_IMPORTS` and has no boundary. A separately linked plugin or test must use
exported symbols only.

The plugin's rule is:

> Do not add an API or binding that needs an unexported librime symbol. Use
> public headers, add an adapter in `src/compat`, or export the symbol upstream
> first.

Symbols that are not exported in librime 1.19.0 and are relevant to this
plugin include:

| Header or type | Not exported |
| --- | --- |
| `rime/gear/filter_commons.h` | whole `TagMatching` (`TagMatching`, `TagsMatch`) |
| `rime/config/config_component.h` | `Config::GetItem`, `GetValue`, `SetBool`, `SetDouble`, `SetString(const string&)` |
| `rime/config/config_types.h` | `ConfigValue` conversions and setters; `ConfigList::Insert`, `Resize`, `begin`, `end`; `ConfigMap::Clear`, `begin`, `end` |
| `rime/module.h` | whole `ModuleManager` (`instance`, `Find`, `LoadModule`) |
| `rime/menu.h` | whole `Menu` |
| `rime/schema.h` | `Schema::Schema()` and `Schema::Schema(const string&)` |
| `rime/composition.h` | `Composition::HasFinishedComposition`, `GetPrompt` |
| `rime/ticket.h` | `Ticket::Ticket(Schema*, const string&)` |
| `rime/dict/reverse_lookup_dictionary.h` | `ReverseLookupDictionary::Load`, `ReverseLookup`, `LookupStems` |
| `rime/commit_history.h` | `CommitHistory::Push` |
| `rime/deployer.h` | `Deployer::user_data_sync_dir()` |

The list is not a complete audit. Overloads are a common trap:
`Config::SetString` exports its `const char*` overload but not
`const string&`; which one binds depends on the argument type. Use the check
script when changing librime calls.

Upstream [rime/librime#1243](https://github.com/rime/librime/pull/1243)
addresses separately built DLLs and marks `Candidate`, `Segment`, the
`Ticket(Schema*, ...)` constructor and missing translation classes. It does not
cover `TagMatching`, the config accessors and iteration, `ModuleManager`,
`Composition`, `Menu` or `Schema`.

## How this plugin avoids the gaps

- Reads `<name>/tags` itself instead of inheriting `TagMatching`.
- Writes config through exported `SetItem` and builds `ConfigValue` objects.
- Walks config lists by index and maps through the public `rime_api` iterator.
- Uses exported `ReverseDb` for `reverse()` and `reverseFile()`.
- Uses the exported `rime::Opencc` methods for `opencc()` inside
  `src/compat/opencc.cc`.
- Builds a default `Ticket` and fills public fields instead of calling the
  unexported `Ticket(Schema*, ...)` constructor.
- Registers test modules through the `rime_api` C API.
- Keeps librime calls in `src/compat`.

`Schema(const string&)` is still not exported in 1.19.0, so with the current
1.19.0 baseline, `engine.applySchema` works only in a merged build. A separately
linked Windows test may receive a runtime error for that operation instead of a
link failure.

The formal baseline is librime `1.19.0`, merged build. `1.19.0` provides
`Spans::vertices()`, the `ReverseDb` exports, user-dictionary updates and
`Projection` loading. librime still does not export `Memory`, `UserDb`,
`LevelDb` or `Schema`; unavailable external-plugin capabilities throw normal
script errors rather than silently falling back.

## Checking ABI changes

After a C++ build, run:

```bash
tools/check-windows-abi.sh <librime>/build
```

This is a manual check listed in the pull request template, not a separate CI
job.

For a merged-mode test executable, plugin objects must be compiled without
`RIME_IMPORTS` while the test imports rime with `RIME_IMPORTS`. The test
therefore links a second object library compiled with `RIME_IMPORTS`
(`rime-js-test-objs` in `CMakeLists.txt`). This costs one extra compile pass and
keeps the Windows link valid.

## The local guard

On Unix, when Python 3 is available, the `rime-js-windows-abi` target runs
`tools/windows-abi-check.py` against both the plugin objects and the test case
objects, and `rime-js-gear-test` depends on it. A call to an unexported member
therefore fails the local build instead of waiting for the Windows job:

```console
cmake --build build --target rime-js-windows-abi
```

The checker compares undefined `rime::` references with
`tools/windows-exports.txt`, a manifest taken from a Windows `rime.dll`.
Regenerate the manifest when the librime build used by CI changes:

```console
tools/windows-abi-check.py --write-exports rime.dll
```

It also has explicit checks for overloads the name manifest cannot express:
the `Ticket(Schema*, ...)` constructor and `Config::SetString(path,
std::string)`. `Schema::Schema` is the one intentional allowance: the Linux
object contains the merged-build arm, while the separately linked Windows test
compiles only the guarded error path.

This is a guard, not a proof. It matches class and method names; a new
unexported overload with an already-exported name still needs the Windows job.
Keep the Windows job required, and do not push feature work straight to the
protected branch.
