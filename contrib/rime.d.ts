// Type definitions for the librime-js component API.
//
// API version: 2 (see `apiVersion` below). The runtime module is `rime`.
// Names are chosen by doc/naming.md: a concept that rime already names keeps
// that name in camelCase, a value is a property, and a host facade gets a new
// name with a mapping in the comment.
//
// Types have no runtime value unless they are also declared with `const` or
// `function` in this file. Import those with `import type`:
//
//     /** @type {import("rime").Candidate} */
//
// The module itself is only available inside librime; a test runner or an IDE
// only needs this file and a jsconfig that includes it.

declare module "rime" {
  // ---------------------------------------------------------------------------
  // Values scripts pass around
  // ---------------------------------------------------------------------------

  /** A value `store` keeps: what `JSON.stringify` can represent. */
  export type JsonValue =
    | string
    | number
    | boolean
    | null
    | JsonValue[]
    | { [key: string]: JsonValue };

  /** rime's modifier bits, for `KeyInfo.modifier`. Combine with `|`. */
  export const KeyModifier: {
    readonly Shift: 1;
    /** Caps Lock. `KeyInfo.caps` reports the same bit. */
    readonly Lock: 2;
    readonly Control: 4;
    readonly Alt: 8;
    readonly Super: 67108864;
    readonly Hyper: 134217728;
    readonly Meta: 268435456;
    readonly Release: 1073741824;
  };

  export type KeyModifier = (typeof KeyModifier)[keyof typeof KeyModifier];

  /** A key event or a parsed key binding. rime's `KeyEvent` and key table. */
  export interface KeyInfo {
    /** rime's canonical spelling, e.g. `space`, `Control+j`, `grave`. */
    readonly repr: string;
    readonly keycode: number;
    /** A bitmask of `KeyModifier` values. */
    readonly modifier: number;
    readonly shift: boolean;
    readonly ctrl: boolean;
    readonly alt: boolean;
    readonly caps: boolean;
    readonly super: boolean;
    readonly release: boolean;
  }

  /** rime's `Preedit`, with JavaScript string indices. */
  export interface Preedit {
    readonly text: string;
    readonly caretPos: number;
    readonly selStart: number;
    readonly selEnd: number;
  }

  /** `Composition::CandidatePreview`, with JavaScript string indices. */
  export interface CandidatePreview {
    readonly textBeforeSelection: string;
    readonly selectedText: string;
    readonly textAfterSelection: string;
  }

  /** One entry of `Context::commit_history()`. */
  export interface CommitRecord {
    readonly type: string;
    readonly text: string;
  }

  /** The fields a script may give a candidate it creates. */
  export interface CandidateSpec {
    text: string;
    comment?: string;
    preedit?: string;
    /** Higher sorts first; rime calls this `quality`. */
    quality?: number;
    /** Defaults to the component identity. */
    type?: string;
    /** JS string indices; both default to the current segment's range. */
    start?: number;
    end?: number;
  }

  /** A plain candidate object, as `getSelectedCandidate()` returns it. */
  export interface CandidateData {
    readonly text: string;
    readonly comment: string;
    readonly preedit: string;
    readonly quality: number;
    readonly type: string;
    readonly start: number;
    readonly end: number;
  }

  /**
   * The concrete rime candidate class. Unlike `Candidate.type`, this is not a
   * behaviour label and cannot be changed by `with()`.
   */
  export type CandidateKind =
    | "sentence"
    | "phrase"
    | "simple"
    | "shadow"
    | "uniquified"
    | "other";

  /** Read-only metadata of a native rime Phrase candidate. */
  export interface CandidatePhrase {
    /** Phrase::language()->name(), or null when the Phrase has no language. */
    readonly language: string | null;
    /** The underlying DictEntry weight, separate from candidate quality. */
    readonly weight: number;
    /** The underlying DictEntry commit_count. */
    readonly commitCount: number;
  }

  /** One syllable, in JavaScript string indices into `context.input`. */
  export interface SyllableSpan {
    readonly start: number;
    readonly end: number;
  }

  /**
   * A half-open range in JavaScript string indices into the input passed to a
   * native translator query. Not a rime type.
   */
  export interface QueryRange {
    readonly start: number;
    readonly end: number;
  }

  /** Fields accepted by `UserDictionary.candidate()`. */
  export interface UserDictionaryCandidateSpec {
    text: string;
    /**
     * Rime's stored code; required and non-empty. For `script_translator`,
     * space-separated syllables from the schema dictionary.
     */
    customCode: string;
    comment?: string;
    preedit?: string;
    /** Defaults to the component identity. */
    type?: string;
    /** Higher sorts first. */
    quality?: number;
    /** rime DictEntry::weight; defaults to 0. */
    weight?: number;
    /** rime DictEntry::commit_count; defaults to 0. */
    commitCount?: number;
    /** JS string indices; both default to the current segment's range. */
    start?: number;
    end?: number;
  }

  /** Fields accepted by `Dictionary.candidate()`. */
  export interface DictionaryCandidateSpec {
    text: string;
    /**
     * Canonical syllables from this dictionary; encoded into DictEntry::code.
     * At least one of `spellings` or `customCode` must be provided.
     */
    spellings?: readonly string[];
    /**
     * Rime's user code; written to DictEntry::custom_code and, when spellings
     * are absent, encoded into DictEntry::code when possible.
     */
    customCode?: string;
    comment?: string;
    preedit?: string;
    /** Defaults to the component identity. */
    type?: string;
    /** Higher sorts first. */
    quality?: number;
    /** rime DictEntry::weight; defaults to 0. */
    weight?: number;
    /** rime DictEntry::commit_count; defaults to 0. */
    commitCount?: number;
    /** JS string indices; both default to the current segment's range. */
    start?: number;
    end?: number;
  }

  /**
   * An opaque, frozen candidate output from Dictionary.candidate() or
   * UserDictionary.candidate(). Yield it from a translator or filter to let
   * Rime turn it into a native Phrase; it has no readable fields. Once yielded,
   * downstream filters receive a normal candidate view whose `with()` keeps
   * the learning identity.
   */
  export interface NativeCandidate {}

  /** Alias for the output of `UserDictionary.candidate()`. */
  export type UserDictionaryCandidate = NativeCandidate;

  /** What `filter` and `translate` may yield. A view keeps its identity. */
  export type CandidateOutput =
    | string
    | CandidateSpec
    | Candidate
    | NativeCandidate;

  /** The fields `candidate.with()` may change. */
  export interface CandidateOverrides {
    text?: string;
    comment?: string;
    preedit?: string;
    type?: string;
    quality?: number;
    /** A JavaScript string index within context.input, with start <= end. */
    start?: number;
    /** A JavaScript string index within context.input, with start <= end. */
    end?: number;
  }

  export type SegmentStatus = "void" | "guess" | "selected" | "confirmed";

  export type ProcessResult = "accepted" | "rejected" | "noop";

  export type ComponentKind =
    | "translator"
    | "filter"
    | "segmentor"
    | "processor";

  /** What `create()` receives. rime: `Ticket` plus the resolved identity. */
  export interface ComponentInfo {
    readonly engine: Engine;
    /** The module identity: default candidate type and log label. */
    readonly name: string;
    /** The config section: the alias after a second `@`, or the identity. */
    readonly namespace: string;
    readonly kind: ComponentKind;
  }

  /** Lookup options shared by `dictionary()` and `userDictionary()`. */
  export interface LookupOptions {
    predictive?: boolean;
    /** 0 means no explicit limit. */
    limit?: number;
  }

  /** One entry from `dictionary().lookup()`. rime: `DictEntry`. */
  export interface DictionaryEntry {
    readonly text: string;
    readonly comment: string;
    readonly preedit: string;
    readonly weight: number;
    /** Canonical syllables decoded from the dictionary code. */
    readonly spellings: readonly string[];
    /** Stored commit count; 0 for static entries. */
    readonly commitCount: number;
  }

  /** One entry from `userDictionary().lookup()`. */
  export interface UserDictionaryEntry extends DictionaryEntry {
    readonly customCode: string;
  }

  /** An entry accepted by `UserDictionary.learn()` and `forget()`. */
  export interface UserDictionaryUpdate {
    text: string;
    /** The code rime stores; usually syllables separated by spaces. */
    customCode: string;
  }

  /** A config value as `get()` returns it: scalars stay scalars. */
  export type ConfigValue =
    | boolean
    | number
    | string
    | null
    | ConfigValue[]
    | { [key: string]: ConfigValue };

  // ---------------------------------------------------------------------------
  // Candidate, segment and composition views
  // ---------------------------------------------------------------------------

  /**
   * A live view of one rime candidate. Fields are prototype getters, so
   * `Object.keys()` is empty and spreading it loses everything; use `with()`.
   * `new Candidate()` throws: the host owns every instance.
   */
  export interface Candidate {
    readonly text: string;
    readonly comment: string;
    readonly preedit: string;
    readonly quality: number;
    /** The kind rime acts on. A filter may relabel it. */
    readonly type: string;
    /** The concrete native candidate class; view only. */
    readonly kind: CandidateKind;
    /** Read-only Phrase metadata; null when this candidate is not a Phrase. */
    readonly phrase: CandidatePhrase | null;
    /** The kind the candidate was produced with, before any relabel. */
    readonly source: string;
    /** The candidate under any shadow; a plain candidate is its own genuine. */
    readonly genuine: Candidate;
    /** The start of the range rime uses for placement and selection. */
    readonly start: number;
    /** The end of the range rime uses for placement and selection. */
    readonly end: number;
    /**
     * The span of the input passed to `engine.translator().query()` or
     * `iterate()` that produced this candidate, in JavaScript string indices
     * into that query input; `null` for other candidate views or when the
     * native range does not fit the query input. Preserved by `with()` and
     * `genuine`; not part of `toJSON()`.
     */
    readonly queryRange: QueryRange | null;
    /**
     * The syllable boundaries rime computed for this candidate, or `null` when
     * it has no syllabifier. A candidate that is not a rime phrase has one
     * span covering its range.
     */
    readonly syllables: readonly SyllableSpan[] | null;
    /** A new view with the same identity and the given fields overridden. */
    with(overrides: CandidateOverrides): Candidate;
    toJSON(): CandidateData;
  }

  /**
   * A live view of one rime segment. Writes go through to the composition.
   * rime: `Segment`.
   */
  export interface Segment {
    readonly start: number;
    readonly end: number;
    readonly length: number;
    readonly status: SegmentStatus;
    readonly selectedIndex: number;
    /** The candidate at `selectedIndex`, or `null`; prepares the menu. */
    readonly selectedCandidate: Candidate | null;
    readonly prompt: string;
    /** A fresh array; editing it does not edit the segment. */
    readonly tags: string[];
    hasTag(tag: string): boolean;
    addTag(tag: string): void;
    removeTag(tag: string): void;
    setPrompt(text: string): void;
    setStatus(status: SegmentStatus): void;
    /** rime: `Segment::GetCandidateAt()`. Prepares the menu. */
    getCandidateAt(index: number): Candidate | null;
  }

  /**
   * A read-only view of the live composition. rime: `Composition` and its
   * `Segmentation` base. It cannot be replaced or reach a segment's menu.
   */
  export interface Composition {
    readonly segments: Segment[];
    /** The last segment, or `null`. rime: `Composition::back()`. */
    readonly back: Segment | null;
    readonly empty: boolean;
    /** JS string indices of the range rime is examining. */
    readonly currentStart: number;
    readonly currentEnd: number;
    /**
     * The union of the selected candidates' syllable boundaries and the
     * segment bounds, in order.
     */
    readonly syllables: readonly SyllableSpan[];
    /** rime: `Composition::HasFinishedComposition()`. */
    hasFinishedComposition(): boolean;
  }

  // ---------------------------------------------------------------------------
  // Configuration and engine
  // ---------------------------------------------------------------------------

  /** rime: `Config`. Values are data, not `ConfigItem` handles. */
  export interface Config {
    /** A value, or `undefined` for an absent path. */
    get(path: string): ConfigValue | undefined;
    /** Writes a value; `true` when rime accepted it. */
    set(path: string, value: ConfigValue): boolean;
    getBool(path: string): boolean | undefined;
    getInt(path: string): number | undefined;
    getDouble(path: string): number | undefined;
    getString(path: string): string | undefined;
    getListSize(path: string): number;
    isNull(path: string): boolean;
    isValue(path: string): boolean;
    isList(path: string): boolean;
    isMap(path: string): boolean;
    setBool(path: string, value: boolean): boolean;
    setInt(path: string, value: number): boolean;
    setDouble(path: string, value: number): boolean;
    setString(path: string, value: string): boolean;
  }

  /**
   * rime: an owned `Config` loaded from a YAML file. Relative paths resolve
   * under `<userDataDir>/`; absolute paths are used as given. A missing file
   * starts empty, while malformed YAML throws.
   */
  export interface ConfigFile extends Config {
    /** Writes the current values back to the file; `false` on I/O failure. */
    save(): boolean;
  }

  /**
   * rime: `Schema`. On `engine.schema`, `selectKeys` is live and the rest is a
   * snapshot; a `schema(id)` snapshot is independent of the engine.
   */
  export interface Schema {
    readonly schemaId: string;
    readonly schemaName: string;
    /** Writable; assigns rime's selection keys. */
    selectKeys: string;
    readonly pageSize: number;
    readonly pageDownCycle: boolean;
    readonly config: Config;
  }

  /** The callback signature for each event `Context.on()` accepts. */
  export interface ContextEventMap {
    commit: () => void;
    update: () => void;
    select: () => void;
    delete: () => void;
    abort: () => void;
    optionUpdate: (name: string) => void;
    propertyUpdate: (name: string) => void;
    unhandledKey: (key: KeyInfo) => void;
  }

  /** An event name, derived from `ContextEventMap`. */
  export type ContextEvent = keyof ContextEventMap;

  /** Options for `Context.on()`. */
  export interface ContextEventOptions {
    /**
     * When to run relative to rime's own handler: `"after"` (default) or
     * `"before"`. Callbacks in one phase run in subscription order.
     */
    order?: "before" | "after";
  }

  /** rime: `Context`. Reads are values or copies, actions are methods. */
  export interface Context {
    readonly input: string;
    readonly caretPos: number;
    /** The end of the accepted prefix. rime: `Segmentation::GetConfirmedPosition()`. */
    readonly confirmedPos: number;
    /** The segment of the current call, or the last one outside a call. */
    readonly segment: Segment | null;
    /** The same array as `composition.segments`. */
    readonly segments: Segment[];
    readonly composition: Composition;
    readonly commitHistory: CommitRecord[];
    readonly options: Record<string, boolean>;
    readonly properties: Record<string, string>;

    // Reads that build a value or prepare state. rime: `Context::Get*()`.
    getCommitText(): string;
    getScriptText(): string;
    getPreedit(): Preedit;
    getCandidatePreview(): CandidatePreview;
    getSelectedCandidate(): CandidateData | null;

    // Predicates. rime: `Context::IsComposing()` and `HasMenu()`.
    isComposing(): boolean;
    hasMenu(): boolean;

    // Composition actions. rime: `Context::Commit()` and friends.
    commit(): boolean;
    pushInput(text: string): boolean;
    popInput(count?: number): boolean;
    deleteInput(count?: number): boolean;
    clear(): void;
    select(index: number): boolean;
    highlight(index: number): boolean;
    deleteCandidate(index: number): boolean;
    confirmCurrentSelection(): boolean;
    deleteCurrentSelection(): boolean;
    beginEditing(): void;
    clearTransientOptions(): void;
    /**
     * Requests a zero-length placeholder segment for the composition update
     * that follows a commit, when the input is empty. Only valid in a commit
     * callback; tags are non-empty strings added alongside the reserved
     * "placeholder" tag. The request is dropped if the next update has input.
     */
    showOnEmpty(tags?: readonly string[]): void;

    // Option and property access. rime: `get_option()` and friends.
    getOption(name: string): boolean;
    setOption(name: string, on: boolean): void;
    getProperty(name: string): string;
    setProperty(name: string, value: string): void;

    // Processor or option/property callback only.
    refreshNonConfirmedComposition(): boolean;
    clearNonConfirmedComposition(): boolean;

    // Processor or select-after callback only.
    setInput(text: string): void;

    // Processor only.
    setCaretPos(pos: number): void;
    clearPreviousSegment(): void;
    reopenPreviousSegment(): boolean;
    reopenPreviousSelection(): boolean;
    abortComposition(): void;

    // rime's notifiers, as named subscriptions. The subscription dies with
    // the component even when `off()` is never called.
    on: <E extends ContextEvent>(event: E, callback: ContextEventMap[E], options?: ContextEventOptions) => Subscription;
  }

  /** The result of `context.on()`. rime: a `boost::signals2` connection. */
  export interface Subscription {
    off(): void;
  }

  /** A built-in processor constructed for this schema. rime: a `Processor`. */
  export interface Processor {
    process(key: string | KeyInfo): ProcessResult;
  }

  /** A built-in translator constructed for this schema. rime: a `Translator`. */
  export interface Translator {
    /**
     * Materialised; the views stay valid after the call. Candidate ranges
     * always use context.input indices, even for a shorter query string.
     */
    query(input: string, segment?: Segment | null, limit?: number): Candidate[];
    /**
     * Lazily pulls candidates as `next()` is called. Candidate ranges always
     * use context.input indices; the views stay valid after the iterator is
     * closed. With no limit it runs to exhaustion; a non-positive limit yields
     * nothing. Breaking out of `for...of` calls `return()` and releases the
     * native translation. A returned iterator is single-pass and tied to the
     * component that made the translator handle.
     */
    iterate(input: string, segment?: Segment | null, limit?: number): IterableIterator<Candidate>;
  }

  /** rime: `Engine`. */
  export interface Engine {
    readonly context: Context;
    readonly schema: Schema;
    /**
     * One object per engine, shared by its components and kept alive while
     * any of them exists. It has no prototype, so every key is plain data.
     */
    readonly shared: Record<string, unknown>;
    /** rime: `Engine::ApplySchema()`, addressed by schema id. */
    applySchema(id: string): void;
    /** rime: `Engine::CommitText()`. */
    commitText(text: string): void;
    /** Feeds a key back through the processor chain. rime: `ProcessKey()`. */
    processKey(key: string): boolean;
    /** A built-in processor, as a schema would name it in `engine/processors`. */
    processor(name: string, options?: { namespace?: string }): Processor;
    /** A built-in translator, as a schema names it in `engine/translators`. */
    translator(name: string, options?: { namespace?: string }): Translator;
  }

  // ---------------------------------------------------------------------------
  // Data and persistence facades
  // ---------------------------------------------------------------------------

  /** A read-only static dictionary. rime: the `Memory` + `Prism` pair. */
  export interface Dictionary {
    lookup(code: string, options?: LookupOptions): DictionaryEntry[];
    /**
     * Decodes the candidate's genuine native Phrase code through this
     * dictionary; null when it is not a Phrase or the code cannot be decoded.
     */
    decode(candidate: Candidate): string[] | null;
    /** Builds a native phrase candidate bound to this dictionary's language. */
    candidate(spec: DictionaryCandidateSpec): NativeCandidate;
  }

  /** The schema's user dictionary. rime: `UserDictionary`. */
  export interface UserDictionary {
    lookup(code: string, options?: LookupOptions): UserDictionaryEntry[];
    learn(entry: UserDictionaryUpdate, commits?: number): boolean;
    forget(entry: UserDictionaryUpdate): boolean;
    /** Builds an opaque candidate output for Rime's native memory to learn. */
    candidate(spec: UserDictionaryCandidateSpec): NativeCandidate;
    reload(): boolean;
  }

  /** A reverse lookup table. rime: `ReverseDb`. */
  export interface Reverse {
    lookup(text: string): string | null;
    lookupStems(text: string): string | null;
  }

  /** A small component-local JSON store. Not rime's userdb or a raw database. */
  export interface Store {
    /** The parsed value, or `undefined` when the key is absent. */
    get(key: string): JsonValue | undefined;
    /** Throws when the value is not representable as JSON. */
    set(key: string, value: JsonValue): void;
    delete(key: string): boolean;
    keys(): string[];
    /** Parsed values, in a plain object with no prototype. */
    entries(): Record<string, JsonValue>;
    clear(): void;
  }

  /** A component's private data directory. Not rime's userdb or a raw database. */
  export interface ComponentData {
    /** Relative file paths with `/`, sorted; optionally filtered by path prefix. */
    list(prefix?: string): string[];
    /** Whether a regular file exists at the relative path. */
    exists(name: string): boolean;
    /** UTF-8 text, or `null` when absent; invalid UTF-8 throws. */
    readText(name: string): string | null;
    writeText(name: string, text: string): void;
    /** A fresh copy, or `null` when absent. */
    readBytes(name: string): Uint8Array | null;
    writeBytes(name: string, bytes: Uint8Array | ArrayBuffer): void;
    /** Removes the file; returns whether it existed. */
    remove(name: string): boolean;
  }

  /** A compiled spelling-algebra rule list. rime: `Projection`. */
  export interface Projection {
    apply(text: string): string | null;
  }

  /** An OpenCC text converter. rime: `Opencc`. */
  export interface Opencc {
    /** Whole-text conversion; unchanged text is returned as given. */
    convertText(text: string): string;
    /** Whole-word dictionary forms; `null` when no entry matches. */
    convertWord(text: string): string[] | null;
    /** Random-variant text conversion; unchanged text is returned as given. */
    randomConvertText(text: string): string;
  }

  // ---------------------------------------------------------------------------
  // Component contracts
  // ---------------------------------------------------------------------------

  /** rime: a `Translator`'s `Query()`. */
  export interface TranslatorHandler {
    translate(input: string, segment: Segment): Iterable<CandidateOutput> | void;
  }

  /** rime: a `Filter`'s `Apply()` and `AppliesToSegment()`. */
  export interface FilterHandler {
    filter(translation: Iterable<Candidate>): Iterable<CandidateOutput> | void;
    /** Optional; without it, `<identity>/tags` decides. */
    tagsMatch?(segment: Segment): boolean;
  }

  /** rime: a `Processor`'s `ProcessKeyEvent()`. */
  export interface ProcessorHandler {
    process(key: KeyInfo): ProcessResult | void;
  }

  /** One segment a segmentor adds. Indices are JS string indices. */
  export interface SegmentSpec {
    start?: number;
    end?: number;
    tags?: string[];
  }

  /** What a segmentor receives. rime: the `Segmentation` being built. */
  export interface SegmentationInfo {
    readonly input: string;
    readonly segments: Segment[];
    readonly segment: Segment | null;
    readonly currentStart: number;
    readonly currentEnd: number;
  }

  /** What a segmentor returns. */
  export interface SegmentorResult {
    segments: SegmentSpec[];
    /** End the segmentor chain for this round. */
    stop?: boolean;
  }

  /** rime: a `Segmentor`'s `Segment()`. */
  export interface SegmentorHandler {
    segment(segmentation: SegmentationInfo): SegmentorResult | false | void;
  }

  /** The object `create()` returns. Missing handlers use the gear's default. */
  export interface HandlerObject {
    translate?: TranslatorHandler["translate"];
    filter?: FilterHandler["filter"];
    tagsMatch?: FilterHandler["tagsMatch"];
    process?: ProcessorHandler["process"];
    segment?: SegmentorHandler["segment"];
    /** Called once when the component is destroyed. Must be idempotent. */
    dispose?(): void;
    [Symbol.dispose]?(): void;
  }

  /** The factory a component module may export instead of bare handlers. */
  export type Create = (info: ComponentInfo) => HandlerObject;

  // ---------------------------------------------------------------------------
  // Runtime exports
  // ---------------------------------------------------------------------------

  /** The contract revision. Independent of the package version. */
  export const apiVersion: 2;

  /** librime's version string. */
  export const version: string;
  export const userDataDir: string;
  export const sharedDataDir: string;
  export const userId: string;
  export const syncDir: string;
  export const distribution: {
    readonly name: string;
    readonly codeName: string;
    readonly version: string;
  };

  /**
   * Reads `installation_id` from `<userDataDir>/installation.yaml` on every
   * call. Returns `null` when the file is missing, invalid or has no non-empty
   * value. Unlike `userId`, this is not a startup snapshot.
   */
  export function getInstallationId(): string | null;

  /** rime: `KeyEvent::Parse()`. `null` when rime rejects the name. */
  export function parseKey(text: string): KeyInfo | null;
  /** rime: `KeySequence::Parse()`, the syntax of `send_sequence`. */
  export function parseSequence(text: string): KeyInfo[] | null;

  /** Opens `<name>.table.bin` and `<name>.prism.bin`. */
  export function dictionary(name: string): Dictionary;
  /** Opens the dictionary a namespace selects. `namespace` defaults to `translator`. */
  export function dictionary(engine: Engine, options?: { namespace?: string }): Dictionary;

  /** Opens the user dictionary that belongs to `name`. */
  export function userDictionary(name: string): UserDictionary;
  /** Opens the user dictionary a namespace selects. */
  export function userDictionary(engine: Engine, options?: { namespace?: string }): UserDictionary;

  /** Opens a reverse dictionary from the schema data directory. */
  export function reverse(name: string): Reverse;
  /** Opens a reverse dictionary from a data file. */
  export function reverseFile(file: string): Reverse;

  /** Opens a small component-local map under the user data directory. */
  export function store(name: string): Store;

  /**
   * Opens a component's private data directory under the user data directory.
   * `scope` defaults to `"schema"`.
   */
  export function componentData(
    engine: Engine,
    options: { name: string; scope?: "schema" | "user" },
  ): ComponentData;

  /** Compiles spelling-algebra rules. */
  export function projection(rules: string[]): Projection;

  /**
   * Opens an OpenCC config. Relative names are looked up under
   * `<userDataDir>/opencc/`, then `<sharedDataDir>/opencc/`; an absolute path
   * is used as given. Old `.ini` configs and missing files throw. A config
   * that exists but fails to load falls back to librime's logging/no-op
   * behavior.
   */
  export function opencc(config: string): Opencc;

  /**
   * Reads a deployed schema config as an independent snapshot; `null` when it
   * is unavailable. Dot-prefixed ids read deployed top-level configs, so
   * `schema(".default")` reads `default.yaml`.
   */
  export function schema(id: string): Schema | null;

  /** Opens a YAML config file for values and explicit `save()` writes. */
  export function configFile(file: string): ConfigFile;

  // The host owns every instance; these values exist so `instanceof` works.
  // The constructor takes a value of type `never`, so `new Context()` cannot be
  // written while TypeScript can still narrow an `instanceof` check.
  type Constructor<T> = { new (impossible: never): T; readonly prototype: T };

  export const Context: Constructor<Context>;
  export const Config: Constructor<Config>;
  export const ConfigFile: Constructor<ConfigFile>;
  export const Schema: Constructor<Schema>;
  export const Engine: Constructor<Engine>;
  export const Candidate: Constructor<Candidate>;
  export const Segment: Constructor<Segment>;
  export const Composition: Constructor<Composition>;
  export const Subscription: Constructor<Subscription>;
  export const Dictionary: Constructor<Dictionary>;
  export const Reverse: Constructor<Reverse>;
  export const Store: Constructor<Store>;
  export const ComponentData: Constructor<ComponentData>;
  export const UserDictionary: Constructor<UserDictionary>;
  export const Projection: Constructor<Projection>;
  export const Opencc: Constructor<Opencc>;
  export const Processor: Constructor<Processor>;
  export const Translator: Constructor<Translator>;
}