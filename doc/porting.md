# Porting existing components

English | [简体中文](porting.zh-CN.md)

Port a component from its behaviour, not from its original file structure. The
contract is in the [JavaScript component API](js-api.md); the samples in
[`sample/`](../sample/) show the supported patterns.

## Workflow

1. Write down what the component observes, decides, emits, keeps between
   rounds, and does on failure.
2. Match each need to an API member. If it seems to need a raw database,
   `eval`, dictionary entries or async handlers, check the
   [design notes](design.md) before adding a workaround.
3. Implement the smallest JavaScript that satisfies the behaviour. Test it with
   the [Node test host](testing.md) and add the case to
   `test/js/samples.test.js`.
4. Add a C++ test only when the behaviour depends on a real dictionary,
   deployment or key routing.
5. Record deliberate differences from the original and update the sample
   README.

Classify the component first. A **product** component would still be needed in
a perfect host, so its needs are candidates for API changes. A **workaround**
exists only because the host lacks something; fix the host or record the
limitation instead of making the workaround part of the contract. **Packaging**
or logging scripts do not need component APIs.

The API was shaped by porting Lua/qjs components from real schemas. Those
schema-specific ports and their data are not part of this repository; it keeps
one representative sample per capability instead.

## Lua and qjs conversions

| Original pattern | Current API |
| --- | --- |
| `constructor(env)` / `finalizer()` | `create({...})` / `dispose()` |
| `new Candidate(...)` or a mutable candidate | a plain candidate spec, `candidate.with({...})`, or `userDictionary().candidate(spec)` when Rime should learn it |
| generator `return iter` to pass upstream through | `yield* iter` |
| Lua leading `*`, role suffixes (`*T`, `*F`, `*P`) | remove; the component type is in the prescription |
| Lua dotted `require` names | relative imports inside ES modules |
| npm dependency | vendor or bundle it; bare `node_modules` resolution is not available |

If a port needs to preserve a candidate's learning identity, yield the upstream
view unchanged or use `candidate.with(...)`; do not rebuild an equivalent
object.

## Capability map

| Porting task | API |
| --- | --- |
| Read input, caret, preedit, selected candidate or commit text | `context` reads, `getPreedit()`, `getCandidatePreview()`, `commitHistory` |
| Walk segments or inspect the composition | `context.segment`, `context.segments`, `context.composition` |
| Rewrite candidate text, comment, preedit or range | `candidate.with({ text, comment, preedit, start, end })` |
| Reorder or hide candidates with lookahead | filter iterable |
| Read schema config, including nested paths | `config.get(path)` and typed getters |
| Keep per-component or per-engine state | `create()` closure, `engine.shared` |
| Persist small records | `store`, or `std` for author-managed files |
| Static dictionary, reverse lookup, user dictionary | `dictionary()`, `reverse()`, `reverseFile()`, `userDictionary()` |
| Build a candidate that Rime learns | `userDictionary().candidate(spec)` |
| Parse key bindings | `parseKey()`, `parseSequence()` |
| Subscribe to events, switch schema or inject keys | `context.on()`, `engine.applySchema()`, `engine.processKey()` |
| Wrap a built-in component | `engine.processor(name, { namespace })`, `engine.translator(name, { namespace })` |
| Read syllable boundaries | `candidate.syllables`, `composition.syllables` |
| Read or build a raw dictionary entry | not available; lookups return copies, and self-produced candidates use `userDictionary().candidate(spec)` |

## Common porting patterns

- **Rewrite only presentation.** Use `candidate.with({ text, comment, preedit,
  start, end })`. A filter that changes text or extends a candidate's range can
  keep the dictionary candidate intact; learning still uses `genuine`.
- **Reorder or suppress.** Read the upstream iterable lazily, keep only as much
  lookahead as needed, and yield in the desired order. Yielding nothing drops
  a candidate. Per-component state belongs in the `create()` closure.
- **Wrap a built-in engine component.** Use
  `engine.processor(name, { namespace })` or
  `engine.translator(name, { namespace })`; the handle is called directly and
  is not registered in the chain.
- **Handle keys and edit the composition.** A processor can use the input
  editing methods, `setInput()`, `setCaretPos()` and the other processor-only
  actions from the API. Re-injected keys go through the chain again, so ignore
  your own injected keys.
- **Read a key binding.** Use `parseKey()` for `accept`, `parseSequence()` for
  `send_sequence`, and compare key codes and modifiers, not `repr` strings.
- **Teach Rime a component's own word.** Build it with
  `userDictionary(engine, { namespace }).candidate({ text, customCode, ... })`
  and yield it from a translator or filter; native memory then learns it on
  commit and deletes it with the candidate. Use `candidate.with()` in a filter
  to change presentation without losing that identity.
- **Persist component data.** Use `store(name)` for small JSON state. Static
  tables belong in the schema as dictionaries or reverse files; learned words
  belong in `userDictionary()`.
- **Keep a component re-editable.** Set a segment's status back to `selected`
  before Rime commits it. `reopenPreviousSegment()` only reopens the trailing
  pending segment and is not an undo-confirm operation.
- **Cut a composition inside a segment.** Use `composition.syllables` and
  `input.slice`; the syllable ranges are JavaScript string indices.

## Data and state rules

Three data kinds have different owners:

- Static schema data: `dictionary()`, `reverse()`, `reverseFile()`. Read-only
  and shared by all users.
- Learned data: `userDictionary()`. `learn()` and `forget()` writes are
  explicit and immediate, not the current composition's native learning
  transaction; a candidate from `userDictionary().candidate()` is learned or
  deleted by Rime's native memory during that transaction.
- Component state: `store()`. Small JSON values, kept in memory and rewritten
  as one file on each change.

Do not put a large static table in `store` or the user dictionary. The
rime-frost auxiliary-code table is the reference case: about 40,000 rows fit
comfortably as a compact typed-array index, while a `Map` of code arrays costs
much more memory. See [design notes](design.md) for the numbers and storage
boundaries.

The original load-to-table path can be mapped as follows:

```text
Lua/Memory lookup       -> dictionary() or userDictionary()
Lua ReverseLookup       -> reverse() or reverseFile()
Lua shared file table   -> static data in the schema, or a compact script index
Lua per-component state -> create() closure, or store() if it must persist
```

## Syllable boundaries

Before treating a feature as missing, check whether an existing API covers the
same outcome. Common workarounds are:

| Apparent need | Available approach |
| --- | --- |
| Delete or suppress a dictionary entry | Filter by yielding nothing; persist marks in `store` when a processor must hide them across sessions. Real deletion stays a dictionary operation. |
| Test whether a candidate is learned | Check its `type` (`user_table`/`user_phrase`) unless the dictionary renames types. |
| Observe or override composition mode | Wrap `ascii_composer` with `engine.processor()` and delegate when needed. |
| Condition the selector on input or copy `popping` | Processor proxies over `selector` and `speller`; `schema.selectKeys` is writable. |
| Parse and inject keys for a context-dependent binding | `parseKey()`, `parseSequence()`, `engine.processKey()` and `context` state; stock `key_binder` only binds unconditional keys. |

## Syllable boundaries

Rime's `Phrase` exposes syllable boundaries through `Spans`. The plugin converts
the UTF-8 byte offsets to JavaScript string indices and exposes copies:

```text
candidate.syllables      -> Array<{ start, end }> | null
composition.syllables    -> Array<{ start, end }>
```

Ranges are ordered half-open spans. `composition.syllables` is the union of
selected candidates' spans and segment bounds. Scripts never receive `Spans`,
`Phrase` or a single candidate's dictionary entry.

## Not available by design

- A dictionary-entry object or a way to build a native-learned candidate from
  arbitrary fields.
- Raw `Memory`, `UserDb` or `LevelDb` access.
- Editing dictionary entries or cancelling learning for one candidate; hide a
  candidate from the menu instead.
- Reading through an earlier filter's rewrite; use `source` and the current
  output.
- A generic "move candidate to index n" helper. Ordering rules differ by
  component; share a JavaScript helper instead.
- `eval`/`load`, explicit GC, async or debounced handlers.
- Cross-component event buses. Components can share state through
  `engine.shared` and subscribe to Rime context events.

The full list of capabilities and the current Windows/ABI limits are in
[design notes](design.md) and [Windows ABI](windows-abi.md).
