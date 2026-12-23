# Testing components without librime

A component's handlers are plain JavaScript. `test/js/` carries a host that
implements the documented `rime` module in pure JavaScript, so a component can
be driven from Node with no build, no dictionary and no input method. It is for
the fast loop while a component is being written; the C++ contract tests in
`test/contract-tests.md` and one real run inside librime remain the release
gate, because the host is a test double.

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

`npm test` runs the host's own tests and the sample tests, and that is also the
shape a component's tests should take. Node 22.15 or newer is needed for
`module.registerHooks`; there are no dependencies.

## Loading a component

`rime.js` is the module a component imports as `rime`. `loader.js` maps that
specifier to the host, and `register.js` installs the mapping for the process:

```bash
node --import ./test/js/register.js --test path/to/tests
```

The loader is also what lets a component use relative imports (`./utils/date.js`)
exactly as it does in librime. `register.js` falls back to the older
asynchronous `module.register` on Node 22.14 and earlier, where the same command
works but prints a deprecation warning.

A component that lives outside the checkout can still use the host: import the
component by its path and point Node at `register.js` from the plugin checkout.
Keep the test beside the component or in `test/js/`; either way the import of
`"rime"` comes from the host, not from a `node_modules` package.

Bun and Deno can load the same host if they are told where `rime` is: a
`tsconfig.json` `paths` entry for Bun, an import map for Deno. The test suite
itself uses `node:test`, so `npm test` is Node-only.

## Driving a component

`createHost()` builds a mock engine with one schema. `schemas`, `schemaId` and
the short form `config` configure it:

```js
const host = createHost({
    config: { partial_commit: { control_digits: true } },
});
```

The host has a loader per gear kind. Each calls the module's `create()` with the
same info the plugin passes (`engine`, `name`, `namespace`, `kind`, `role`) and
returns the handler object plus a driver:

| Loader | Driver | Returns |
| --- | --- | --- |
| `host.translator(module, info)` | `query(input, segment?, limit?)` | `Candidate[]` |
| `host.filter(module, info)` | `apply(translation, segment?)` | `Candidate[]` |
| `host.processor(module, info)` | `process(reprOrKey)` | `"accepted"`, `"rejected"` or `"noop"` |
| `host.segmentor(module, info)` | `segment()` | the handler's result |

`info` defaults to the gear kind as the name. Pass `{ name, namespace, role }`
when the component reads them, as `sample/js/calculator_translator.js` does with
`name`.

The composition is set through `host.compose()`; a candidate spec may carry the
syllable spans a `Phrase` would expose. `syllables` is a test-host extension, not
part of the component contract:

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

Commits reach `host.committed`, in the order the engine would emit them.
`host.update()` fires the update notifier, as the engine does after it
recomputes: a component that listens to `update` uses it to see the composition
that `compose()` built. `component.dispose()` runs `dispose()` and drops the
subscriptions the component made through `context.on()`, including a
subscription made while a handler runs.

`reverse()` reads a table the host registers, keyed by dictionary name:

```js
const host = createHost({
    config: { translator: { dictionary: "wanxiang_pro" } },
    reverse: { wanxiang_pro: { "你": "ni", "好": "hao" } },
});
```

The value is what the plugin's reverse lookup returns for that text, so a
dictionary that writes `ni;NI` keeps both parts. `reverseFile()` is still
missing.

## What the host models

- `Candidate`, `Segment`, `Composition` as read-only views, including `with()`,
  `genuine`, `syllables`, tags and statuses.
- `Context`: input, caret, confirmed position, segments, commit history,
  options and properties, the read helpers, the composition actions and the
  events. Actions emit the notifier a subscription would receive.
- `Config` with `/`-separated paths and the typed getters and setters,
  `Schema`, `Engine` (including `shared`), `store` with the same JSON values,
  file envelope and atomic write, and `reverse()` over the registered table.
- `KeyInfo` through `harness.key("Control+d")`, with rime's X11 keysyms and
  modifier masks, so a processor sees the same `repr`, `keycode` and flags.
- The translator, filter and segmentor defaults: a string becomes a candidate
  with the component's type and the segment's range.

## What it does not model

These entries throw an `UnsupportedError` that names the feature, rather than
returning something plausible:

- `dictionary()`, `userDictionary()`, `reverseFile()`, `projection()`,
  `parseKey()`, `parseSequence()`
- `engine.processKey()`, `engine.processor()`, `engine.translator()`
- `context.clearPreviousSegment()`, `reopenPreviousSegment()`,
  `reopenPreviousSelection()`

The host also does not run the processor chain, build menus from translators, or
apply rime's engine policy: `context.select()` marks the segment selected but
does not commit at the end of the input, and `refreshNonConfirmedComposition()`
does nothing. Tests that depend on those interactions belong in the C++ gear
tests, which drive a real engine.

Other differences worth knowing:

- A candidate and its prototype are frozen and have no own fields, like the
  native view; `{ ...candidate }` therefore yields `{}`. Yield a spec or use
  `with()`.
- `Composition.hasFinishedComposition()` follows the plugin's rule (the last
  non-empty segment is selected), which is what a component actually sees on
  Windows, not the unexported `Composition` method.
- `Context._reset`, `_enter` and the other `_`-prefixed members, plus the
  `__host` export, are harness plumbing. They do not exist in librime and a
  component must not use them.

When the host and librime disagree, librime is right: adjust the host, and add
the case to the host tests so the divergence does not return.
