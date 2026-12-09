# Windows plugin ABI: what a plugin cannot link against

Notes collected while adding a Windows CI job to this plugin. They are kept
here so the findings are not lost, and are **not** filed upstream yet.

Everything below was measured against librime 1.18.0 with MSVC 14.52 and
MinGW-w64 16.2, and reproduced on GitHub Actions (`windows-latest`,
`windows-11-arm`).

## How the boundary works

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

- `rime.dll` exports **only** the symbols marked `RIME_DLL`, plus the inline
  members of a class marked `RIME_DLL`.
- In a **merged** build (`BUILD_MERGED_PLUGINS=ON`, the default on Windows)
  plugin objects are compiled into `rime.dll` with `RIME_DLL` empty, so no
  boundary exists and nothing can fail to link.

So a Windows build of a plugin is safe as long as it is merged. The boundary
only appears when something links plugin objects **against `rime.lib`** — that
is, when a plugin has its own test executable, or when it is built as a
separate DLL.

Upstream PR [#1243][pr1243] is about the separate-DLL case, and the Windows
loader is still a stub (`plugins/plugins_module.cc` returns an empty path under
`_WIN32`), so nothing loads external plugins on Windows today.

## What we hit

`rime-js-gear-test.exe` links the plugin's objects plus `rime.lib`, because it
drives the components against a real engine. Both toolchains failed to link,
with the same 8 symbols:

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

After those were worked around, the same link failed differently:

```
rime.lib(rime.dll) : error LNK2005: rime::Candidate::Candidate(...) already defined in candidate_spec.cc.obj
rime.lib(rime.dll) : error LNK2005: rime::Candidate::~Candidate(void) already defined in candidate_spec.cc.obj
rime.lib(rime.dll) : error LNK2005: rime::Translation::exhausted(void) const already defined in js_translation.cc.obj
```

The plugin's own copy was compiled with `RIME_DLL` empty, so an inline member
of a class marked `RIME_DLL` (which `rime.dll` exports) was emitted as a
definition in the plugin's object as well.

## What librime-lua needs

`librime-lua` inherits `TagMatching` and uses `Config::SetBool`/`SetDouble`/
`SetString` exactly like this plugin did, so it needs the same symbols. It has
no CI failure because it has **no test executable**: `plugins/lua` has no
`add_test`, and upstream's Windows job runs `ctest --test-dir build\test`,
which contains only `rime_test`. And on Windows the plugin is built merged
(`build.bat` does not turn `BUILD_MERGED_PLUGINS` off), so nothing of it
crosses the boundary. On other platforms it *is* built as a separate plugin,
but `RIME_DLL` expands to nothing there, so no symbols are hidden.

Undefined librime symbols in `rime-lua-objs` (Release, merged) give a list of
what a separately linked plugin or test would have to import. The ones a plugin
is likely to reach, each confirmed against the header:

| Header | Not exported |
| --- | --- |
| `rime/gear/filter_commons.h` | whole `TagMatching` |
| `rime/config/config_component.h` | `Config::GetItem`, `GetValue`, `SetBool`, `SetDouble`, `SetString(const string&, const string&)` |
| `rime/config/config_types.h` | `ConfigValue::GetBool`, `GetDouble`, `SetBool`, `SetInt`, `SetDouble`, `SetString` (both overloads); `ConfigList::Insert`, `Resize`, `begin`, `end`; `ConfigMap::Clear`, `begin`, `end` |
| `rime/composition.h` | `Composition::HasFinishedComposition`, `GetPrompt` |
| `rime/menu.h` | whole `Menu` |
| `rime/schema.h` | `Schema::Schema()` |
| `rime/module.h` | whole `ModuleManager` |

Spot-checked by hand: each listed declaration has no `RIME_DLL` and an
out-of-line definition, so the symbol is absent from the DLL. The list is not
a complete audit, because matching annotations to symbols cannot tell overloads
apart. `Config::SetString` has an exported `const char*` overload and an
unexported `const string&` one, which breaks only when a call site's argument
type changes. A first pass missed `ConfigValue::SetInt`, `ConfigValue::SetString`
and `ConfigMap::Clear` the same way, because a similarly named declaration
nearby is exported.

Most of the rest are deep internals that only a binding which wraps
everything touches: `Memory`, `Poet`, `Spans`, `Switcher`, `TableTranslator`,
`UnityTableEncoder`, `ScriptTranslator`, `ReverseLookupDictionary`,
`CommitHistory`, `Segment`'s own methods. `Segment` and most `translation.h`
classes are covered by #1243.

## Where #1243 leaves off

[#1243][pr1243] (open, with changes requested) marks, among
others, `Candidate`, `Segment`, `Ticket(Schema*, ...)` and the missing
`Translation` subclasses, and adds `RIME_IMPORTS` to separately built plugins
via `COMPILE_DEFINITIONS` on the plugin directory.

It does not touch:

- `rime/gear/filter_commons.h` (`TagMatching`)
- `rime/config/config_component.h` and `config_types.h` (setters, iteration)
- `rime/module.h` (`ModuleManager`)
- `rime/composition.h`, `rime/menu.h`, `rime/schema.h`

Those are the gaps this plugin had to work around.

## The merged-mode test problem

A plugin test in a merged build is a third configuration that neither upstream
nor #1243 addresses: the plugin's objects belong inside `rime.dll` (so they
must be compiled **without** `RIME_IMPORTS`), while the test executable is a
separate binary that must **import** rime (so it needs `RIME_IMPORTS`).

One compilation cannot be both. Here, the test links a second object library
compiled with `RIME_IMPORTS` (`rime-js-test-objs` in `CMakeLists.txt`), which
costs one extra compile pass of the plugin's sources and is what makes the
Windows link succeed. This is a general pattern for any merged-mode plugin
that wants tests that link plugin objects.

## Draft issue (not filed)

> **Title**: `RIME_DLL`: a plugin cannot link against the config and gear helpers it is meant to use
>
> **Body**: On Windows, `rime.dll` exports only `RIME_DLL`-marked symbols.
> Writing a C++ test for a plugin (or building it as a separate DLL, once
> #1243 lands) runs into missing exports. Reproduced with a plugin that only
> follows documented patterns:
>
> - `TagMatching` (`rime/gear/filter_commons.h`) has no `RIME_DLL` at all,
>   although every built-in filter inherits it and plugins are expected to do
>   the same.
> - `Config`'s setter set is export-inconsistent: `SetInt` is exported,
>   `SetBool`/`SetDouble`/`SetString(const string&)` are not. The
>   `const char*` overload of `SetString` is exported while the `std::string`
>   one is not, so which one binds depends on the caller's argument type.
> - `ConfigValue` exports `GetInt`/`GetString` but not `GetBool`/`GetDouble`/
>   `SetBool`/`SetInt`/`SetDouble`/`SetString`.
> - `ConfigList`/`ConfigMap` export element access and mutation but not
>   `begin()`/`end()`, so range-for does not link.
> - `ModuleManager` is not exported, so a test cannot register the plugin's
>   module the way rime does.
>
> #1243 completes the export set for the classes a plugin derives from
> (`Candidate`, `Segment`, `Translation` subclasses), but not for the helpers
> above. Request: mark `TagMatching`, the `Config`/`ConfigValue` accessors and
> setters, `ConfigList`/`ConfigMap` iteration, and `ModuleManager` with
> `RIME_DLL`. The export set already exists for this purpose; these are
> omissions inside it rather than new ABI.

## What this plugin did instead

Nothing above is required for the plugin to work on Windows, because Windows
builds are merged. The plugin avoids the gaps rather than depending on them:

- reads `<name>/tags` itself instead of inheriting `TagMatching`;
- writes config values through the exported `SetItem`, building a
  `ConfigValue`, instead of the unexported setters;
- walks `ConfigList` by index instead of range-for;
- enumerates a `ConfigMap` through the exported `rime_api` iterator
  (`config_begin_map`/`config_next`/`config_end`), which does the walk inside
  `rime.dll`, instead of `ConfigMap::begin/end`;
- sets up modules in tests through the `rime_api` C API instead of
  `ModuleManager`.

[pr1243]: https://github.com/rime/librime/pull/1243
