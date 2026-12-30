# Testing components without librime

English | [简体中文](testing.zh-CN.md)

Component handlers are plain JavaScript. `test/js/` contains a host that
implements the documented `rime` module in JavaScript, so a component can run
in Node without a build, a dictionary or an input method.

```js
import test from "node:test";
import assert from "node:assert/strict";

import { createHost } from "./test/js/harness.js";
import * as sample from "./sample/js/date_translator.js";

test("date_translator answers its own input", () => {
    const host = createHost();
    const translator = host.translator(sample, { name: "date_translator" });
    const candidates = translator.query("date");
    assert.equal(candidates.length, 2);
});
```

`npm test` runs the host tests and all sample tests. It needs Node `22.15` or
newer for `module.registerHooks` and has no dependencies.

Node `22.14` and earlier fall back to the asynchronous `module.register`. The
same command works there but prints a deprecation warning.

## Load a component

`test/js/rime.js` implements `rime` for the host. `loader.js` maps the module
specifier to it, and `register.js` installs that mapping for the Node process:

```bash
node --import ./test/js/register.js --test path/to/tests
```

The loader also resolves relative imports such as `./utils/date.js` the same
way librime does.

For a component outside this checkout, import it by path and point Node at this
repository's `register.js`. Tests can live beside the component or in
`test/js/`. `"rime"` always comes from the test host, not from a
`node_modules` package.

Bun and Deno can load the same host with a `tsconfig.json` `paths` entry or an
import map. The test suite uses `node:test`, so `npm test` is Node-only.

## Build a test fixture

`createHost()` creates a mock engine with one schema. Pass `schemas`,
`schemaId`, or the short `config` form:

```js
const host = createHost({
    config: { partial_commit: { control_digits: true } },
});
```

Each gear loader calls the module's `create()` with `engine`, `name`,
`namespace` and `kind`, then returns the handler object and a driver:

| Loader | Driver | Returns |
| --- | --- | --- |
| `host.translator(module, info)` | `query(input, segment?, limit?)` | `Candidate[]` |
| `host.filter(module, info)` | `apply(translation, segment?)` | `Candidate[]` |
| `host.processor(module, info)` | `process(reprOrKey)` | `"accepted"`, `"rejected"` or `"noop"` |
| `host.segmentor(module, info)` | `segment()` | the handler's result |

`info` defaults the name to the gear kind. Pass `{ name, namespace }` when the
component reads them, as `sample/js/calculator_translator.js` does with `name`.

Set the composition through `host.compose()`. A candidate spec may carry
`syllables`, standing in for the spans of a `Phrase`, `kind`/`phrase` to model
its native class and metadata, and `queryRange` to model native query
provenance. `syllables`, `kind`, `phrase` and `queryRange` are all test-host
extensions, not part of a plain candidate's contract; `queryRange` only models
provenance from a native query view:

```js
host.compose({
    input: "nihaoa",
    segments: [
        { start: 0, end: 2, status: "selected", candidates: [{ text: "你" }] },
        {
            start: 2,
            end: 6,
            status: "guess",
            candidates: [{ text: "好嘛", syllables: [{ start: 2, end: 4 }, { start: 4, end: 6 }] }],
        },
    ],
});
```

Committed text arrives in `host.committed`, in engine order. `host.update()`
fires the update notifier, so a component listening to `update` sees the
composition set by `compose()`. `component.dispose()` calls the handler's
`dispose()` and drops every subscription made through `context.on()`, including
one made while a handler runs.

`reverse()` reads a table registered with the host:

```js
const host = createHost({
    config: { translator: { dictionary: "example_dict" } },
    reverse: { example_dict: { "你": "ni", "好": "hao" } },
});
```

The value should match what the plugin's reverse lookup returns. For a
dictionary that stores `ni;NI`, both parts are kept. The host does not yet
implement `reverseFile()`.

## What the host models

- `Candidate` and `Composition` as read-only views; candidates include `with()`,
  `genuine`, `syllables`, `kind`, `phrase` and `queryRange`.
- `Segment` as a writable view: `addTag()`, `removeTag()`, `setStatus()` and
  `setPrompt()` mutate the live segment; `tags` itself is a read-only array.
- `Context`: input, caret, confirmed position, segments, commit history,
  options, properties, read helpers, composition actions and events. Actions
  fire the notifier a subscription would receive. Entry-point permissions,
  native index clamping, event-callback scopes and error containment follow the
  runtime contract.
- `Config` with `/`-separated paths, `@N` list entries, scalar coercion on
  read, typed getters and setters, plus `Schema` and `Engine` (including
  `shared`).
- `store` with the same JSON rules, file envelope and atomic write.
- `componentData` with the same directory layout, symlink/path checks, UTF-8
  validation and per-file atomic write.
- Handler failures apply the documented fallbacks and log through
  `console.error`; subscriptions made during `create()`, handlers or event
  callbacks are released by `dispose()`.
- `reverse()` over the registered table.
- `KeyInfo` through `harness.key("Control+d")`, using Rime's X11 keysyms and
  modifier masks so a processor sees the same `repr`, `keycode` and flags.
- Translator, filter and segmentor defaults: a string becomes a candidate with
  the component's type and the segment's range.

Candidate views and their prototypes are frozen and have no own fields, so
`{ ...candidate }` produces `{}`. Yield a spec or use `with()`.

`Composition.hasFinishedComposition()` follows the plugin's rule: the last
non-empty segment is selected. This is what a component sees on Windows, not
the unexported `Composition` method.

## What it does not model

These APIs throw an `UnsupportedError` naming the feature instead of returning
a plausible result:

- `dictionary()`, `userDictionary()`, `reverseFile()`, `projection()`,
  `opencc()`, `schema()`, `configFile()`.
- `parseKey()`, `parseSequence()`.
- `engine.processKey()`, `engine.processor()`, `engine.translator()`.
- `context.clearPreviousSegment()`, `reopenPreviousSegment()`,
  `reopenPreviousSelection()`.

The host also does not run the processor chain, build menus from translators,
or apply Rime's engine policy:

- `context.select()` marks the segment selected but does not commit at the end
  of the input.
- `context.on()` accepts and validates `{ order }` and runs `before` callbacks
  before `after` callbacks, but there is no Rime handling between the two
  phases.
- `refreshNonConfirmedComposition()` checks permissions but does nothing.
- Handles and views are not invalidated after `dispose()`; tests for lease
  errors and call-scoped view lifetimes belong in the C++ gear tests.
- `getInstallationId()` reads the simple top-level scalar written by Rime, not
  the full YAML grammar.

Tests that depend on those interactions belong in the C++ gear tests, which
drive a real engine.

`Context._reset`, `_enter` and the other `_`-prefixed members, plus the
`__host` export, are test-host plumbing. They do not exist in librime and a
component must not call them.

When the host and librime disagree, librime is right. Fix the host and add a
host test so the divergence stays fixed. Before release, run the
[contract tests](contract-tests.md) and at least one run inside real librime.
