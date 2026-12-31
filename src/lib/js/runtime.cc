#include "lib/js/runtime.h"

#include <quickjs-libc.h>
#include <rime/common.h>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

namespace rime {
namespace js {

namespace {

// Resolves a well-known symbol to its atom. Returns JS_ATOM_NULL when the
// engine does not define it, leaving no pending exception behind.
JSAtom SymbolAtom(JSContext* ctx, JSValueConst symbol, const char* name) {
    JSValue value = JS_GetPropertyStr(ctx, symbol, name);
    if (JS_IsException(value)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return JS_ATOM_NULL;
    }
    JSAtom atom =
        JS_IsSymbol(value) ? JS_ValueToAtom(ctx, value) : JS_ATOM_NULL;
    JS_FreeValue(ctx, value);
    return atom;
}

// Error.stack holds the call frames only, so the message comes from the error
// itself and the two are joined.
std::string DescribeError(JSContext* ctx, JSValueConst value) {
    std::string text = ToString(ctx, value);
    JSValue stack = JS_GetPropertyStr(ctx, value, "stack");
    if (JS_IsException(stack)) {
        // Leave no pending exception behind: quickjs treats an unconsumed one
        // as a broken context.
        JS_FreeValue(ctx, JS_GetException(ctx));
    } else if (!JS_IsUndefined(stack)) {
        const std::string frames = ToString(ctx, stack);
        if (!frames.empty()) {
            text += '\n';
            text += frames;
        }
    }
    JS_FreeValue(ctx, stack);
    return text;
}

std::string FormatArgument(JSContext* ctx, JSValueConst value) {
    if (JS_IsError(value)) {
        return DescribeError(ctx, value);
    }
    // An object reads better as JSON than as "[object Object]". Values JSON
    // cannot represent (a cycle, a BigInt, a throwing toJSON) fall back to the
    // value's own string form.
    if (JS_IsObject(value)) {
        JSValue json = JS_JSONStringify(ctx, value, JS_UNDEFINED, JS_UNDEFINED);
        if (JS_IsException(json)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
        } else if (!JS_IsUndefined(json)) {
            Value text(ctx, json);
            return ToString(ctx, text.get());
        } else {
            JS_FreeValue(ctx, json);
        }
    }
    return ToString(ctx, value);
}

// A value that still cannot be shown (a Symbol, a BigInt inside JSON, a
// hostile toString) is reported rather than thrown: logging is for debugging
// and must never be the thing that breaks a component.
std::string FormatArgumentSafely(JSContext* ctx, JSValueConst value) {
    try {
        return FormatArgument(ctx, value);
    } catch (const Exception&) {
        return "<unprintable value>";
    }
}

bool ReadFile(const std::filesystem::path& file, std::string* contents) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    *contents = buffer.str();
    return true;
}

// Reduces a path to the one form a file has, so two spellings of it compare
// equal. The textual step collapses "." and ".." first, which keeps the result
// independent of whether the file exists; MinGW's weakly_canonical left
// "sub/../helper.js" as it was. The canonical step then resolves symbolic links
// where it can, and the textual form is kept when it cannot.
std::filesystem::path CanonicalPath(const std::filesystem::path& path) {
    const std::filesystem::path normalized = path.lexically_normal();
    std::error_code error;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(normalized, error);
    return error ? normalized : canonical;
}

// Finds one module under a root: the exact name, then ".js", then an index.js
// inside a directory. Returns an empty path when none is a regular file.
std::filesystem::path FindModuleInRoot(const std::filesystem::path& root,
                                       const std::string& specifier) {
    std::error_code error;
    for (const std::filesystem::path& candidate :
         {root / specifier, root / (specifier + ".js"),
          root / specifier / "index.js"}) {
        if (std::filesystem::is_regular_file(candidate, error)) {
            return CanonicalPath(candidate);
        }
    }
    return {};
}

// Reads a positive count from an environment variable, returning 0 for unset.
//
// A value that is not a positive integer is reported and treated as unset,
// rather than converted. atoi would turn "-1" into a huge size_t and a value
// past INT_MAX into anything at all, so a typo in a variable meant to bound a
// script could silently remove the bound instead of failing to apply it.
size_t PositiveFromEnvironment(const char* name) {
    const char* value = std::getenv(name);
    if (!value || !*value) {
        return 0;
    }
    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(value, &end, 10);
    if (errno != 0 || end == value || *end != '\0' || parsed <= 0) {
        LOG(WARNING) << "js: ignoring " << name << "='" << value
                     << "', which is not a positive integer";
        return 0;
    }
    return static_cast<size_t>(parsed);
}

// Defaults keep the plugin's behaviour unchanged; both knobs only take effect
// when the matching environment variable is set.
std::chrono::milliseconds TimeoutFromEnvironment() {
    return std::chrono::milliseconds(
        PositiveFromEnvironment("RIME_JS_TIMEOUT_MS"));
}

size_t MemoryLimitFromEnvironment() {
    constexpr size_t kBytesPerMegabyte = 1024 * 1024;
    const size_t megabytes = PositiveFromEnvironment("RIME_JS_MEMORY_MB");
    if (megabytes > SIZE_MAX / kBytesPerMegabyte) {
        LOG(WARNING) << "js: ignoring RIME_JS_MEMORY_MB, which is too large to "
                        "be a byte count";
        return 0;
    }
    return megabytes * kBytesPerMegabyte;
}

}  // namespace

Runtime::Runtime() {
    runtime_ = JS_NewRuntime();
    if (!runtime_) {
        throw Exception("cannot create JavaScript runtime", "");
    }
    JS_SetRuntimeOpaque(runtime_, this);

    if (size_t limit = MemoryLimitFromEnvironment()) {
        JS_SetMemoryLimit(runtime_, limit);
    }
    timeout_ = TimeoutFromEnvironment();
    JS_SetInterruptHandler(runtime_, &Runtime::Interrupt, this);

    // The libc modules keep per-runtime state; their handlers must exist before
    // any of them is imported.
    js_std_init_handlers(runtime_);
    JS_SetModuleLoaderFunc2(runtime_, &Runtime::NormalizeModule,
                            &Runtime::ModuleLoader, nullptr, nullptr);

    context_ = JS_NewContext(runtime_);
    if (!context_) {
        ReleaseRuntime();
        throw Exception("cannot create JavaScript context", "");
    }
    js_init_module_std(context_, "std");
    js_init_module_os(context_, "os");
    InstallConsole();

    // The iterator protocol is identified by a well-known symbol; its atom is
    // needed to drive script iterables from C++. Symbol.dispose is the
    // standard way for a component to release its own resources.
    JSValue global = JS_GetGlobalObject(context_);
    JSValue symbol = JS_GetPropertyStr(context_, global, "Symbol");
    iterator_atom_ = SymbolAtom(context_, symbol, "iterator");
    dispose_atom_ = SymbolAtom(context_, symbol, "dispose");
    JS_FreeValue(context_, symbol);
    JS_FreeValue(context_, global);
    try {
        InitAtoms();
    } catch (...) {
        ReleaseRuntime();
        throw;
    }
}

Runtime::~Runtime() {
    shared_namespace_.Reset();
    modules_.clear();
    if (context_) {
        for (auto& entry : shared_objects_) {
            JS_FreeValue(context_, entry.second.object);
        }
    }
    shared_objects_.clear();
    ReleaseRuntime();
}

namespace {

void FreeAtom(JSContext* ctx, JSAtom& atom) {
    if (atom != JS_ATOM_NULL) {
        JS_FreeAtom(ctx, atom);
        atom = JS_ATOM_NULL;
    }
}

}  // namespace

const Atoms& AtomsOf(JSContext* ctx) {
    return Runtime::From(ctx)->atoms();
}

void Runtime::InitAtoms() {
    const auto intern = [this](const char* name) {
        JSAtom atom = JS_NewAtom(context_, name);
        if (atom == JS_ATOM_NULL) {
            JS_FreeValue(context_, JS_GetException(context_));
            throw Exception(
                std::string("cannot intern property '") + name + "'", "");
        }
        return atom;
    };
#define RIME_JS_ATOM_INIT(field, name) atoms_.field = intern(name);
    RIME_JS_ATOMS(RIME_JS_ATOM_INIT)
#undef RIME_JS_ATOM_INIT
}

void Runtime::FreeAtoms() {
    FreeAtom(context_, iterator_atom_);
    FreeAtom(context_, dispose_atom_);
#define RIME_JS_ATOM_FREE(field, name) FreeAtom(context_, atoms_.field);
    RIME_JS_ATOMS(RIME_JS_ATOM_FREE)
#undef RIME_JS_ATOM_FREE
}

void Runtime::ReleaseRuntime() {
    if (runtime_) {
        // The libc handlers hold values of their own and go before the context
        // they were made in, the order quickjs-libc itself uses.
        js_std_free_handlers(runtime_);
    }
    if (context_) {
        FreeAtoms();
        JS_FreeContext(context_);
        context_ = nullptr;
    }
    if (runtime_) {
        JS_FreeRuntime(runtime_);
        runtime_ = nullptr;
    }
}

uint64_t Runtime::RetainShared(Engine* engine) {
    auto found = shared_objects_.find(engine);
    if (found == shared_objects_.end()) {
        Value object = NewNullObject(context_);
        SharedState state;
        state.object = object.get();
        state.token = next_shared_token_++;
        found = shared_objects_.emplace(engine, state).first;
        object.release();
    }
    ++found->second.refs;
    return found->second.token;
}

JSValue Runtime::SharedObject(Engine* engine) {
    auto found = shared_objects_.find(engine);
    if (found == shared_objects_.end()) {
        JS_ThrowInternalError(context_, "engine.shared has no owner");
        ThrowPending(context_);
    }
    return JS_DupValue(context_, found->second.object);
}

void Runtime::ReleaseShared(Engine* engine, uint64_t token) {
    auto found = shared_objects_.find(engine);
    if (found == shared_objects_.end() || found->second.token != token) {
        return;
    }
    if (--found->second.refs == 0) {
        JS_FreeValue(context_, found->second.object);
        shared_objects_.erase(found);
    }
}

Runtime* Runtime::From(JSContext* ctx) {
    return From(JS_GetRuntime(ctx));
}

Runtime* Runtime::From(JSRuntime* runtime) {
    return static_cast<Runtime*>(JS_GetRuntimeOpaque(runtime));
}

void Runtime::SetSearchPaths(std::vector<std::filesystem::path> roots) {
    search_paths_ = std::move(roots);
}

std::filesystem::path Runtime::Resolve(const std::string& specifier) const {
    if (specifier.empty()) {
        return {};
    }
    std::error_code error;
    std::filesystem::path given(specifier);
    if (given.is_absolute()) {
        return std::filesystem::is_regular_file(given, error)
                   ? CanonicalPath(given)
                   : std::filesystem::path();
    }
    // A relative path is first tried against the process directory, which is
    // how an import that survived normalization arrives here. A component
    // ticket that writes "./name.js" means the search path, so a miss falls
    // through to the roots below.
    if ((specifier.rfind("./", 0) == 0 || specifier.rfind("../", 0) == 0) &&
        std::filesystem::is_regular_file(given, error)) {
        return CanonicalPath(given);
    }

    for (const auto& root : search_paths_) {
        if (auto file = FindModuleInRoot(root, specifier); !file.empty()) {
            return file;
        }
    }
    return {};
}

Runtime::ComponentFile Runtime::ResolveComponent(
    const std::string& specifier,
    const std::string& schema_id) const {
    ComponentFile result;
    if (specifier.empty()) {
        return result;
    }
    // Schema scope applies to a bare name only. A specifier with a separator
    // is an explicit path from the search root, as it has always been.
    const bool bare = specifier.find('/') == std::string::npos &&
                      specifier.find('\\') == std::string::npos;
    if (bare && !schema_id.empty()) {
        const std::string scoped = schema_id + "/" + specifier;
        for (const auto& root : search_paths_) {
            if (auto file = FindModuleInRoot(root, scoped); !file.empty()) {
                result.file = std::move(file);
                result.scoped = true;
                return result;
            }
        }
    }
    result.file = Resolve(specifier);
    return result;
}

JSModuleDef* Runtime::ModuleLoader(JSContext* ctx,
                                   const char* name,
                                   void* /*opaque*/,
                                   JSValueConst /*attributes*/) {
    auto* self = static_cast<Runtime*>(JS_GetRuntimeOpaque(JS_GetRuntime(ctx)));
    return self->LoadModule(ctx, name);
}

// Joins a relative specifier with the importing module's directory. quickjs's
// default normalizer splits the base name on '/', so a base built from a
// Windows path, where the last separator may be '\', loses its directory.
//
// The result is written with forward slashes because it doubles as the name
// quickjs registers the module under, and quickjs compares that name with the
// one it resolved an import to. Every producer of a name has to agree, and the
// canonical form makes two spellings of a file one module as well.
char* Runtime::NormalizeModule(JSContext* ctx,
                               const char* base,
                               const char* name,
                               void* /*opaque*/) {
    if (name[0] != '.') {
        return js_strdup(ctx, name);
    }
    const std::filesystem::path joined =
        std::filesystem::path(base).parent_path() / name;
    const std::string text = CanonicalPath(joined).generic_string();
    return js_strdup(ctx, text.c_str());
}

JSModuleDef* Runtime::LoadModule(JSContext* ctx, const char* name) {
    const std::filesystem::path file = Resolve(name);
    if (file.empty()) {
        JS_ThrowReferenceError(ctx, "could not resolve module '%s'", name);
        return nullptr;
    }
    std::string source;
    if (!ReadFile(file, &source)) {
        JS_ThrowReferenceError(ctx, "could not read module '%s'",
                               file.string().c_str());
        return nullptr;
    }
    // Named by the specifier the engine resolved, not by the file: quickjs
    // looks a module up by the name it resolved and compares it with the name
    // the module was registered under, so the two have to be one string.
    JSValue module = CompileModule(ctx, source, name);
    if (JS_IsException(module)) {
        return nullptr;
    }
    auto* definition = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(module));
    JS_FreeValue(ctx, module);
    return definition;
}

JSValue Runtime::CompileModule(JSContext* ctx,
                               const std::string& source,
                               const std::string& filename) {
    JSValue module =
        JS_Eval(ctx, source.c_str(), source.size(), filename.c_str(),
                JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(module)) {
        return module;
    }
    // Gives the module an import.meta with a usable url.
    if (js_module_set_import_meta(ctx, module, true, false) < 0) {
        JS_FreeValue(ctx, module);
        return JS_EXCEPTION;
    }
    return module;
}

void Runtime::ConsumeResult(JSContext* ctx, JSValue result) {
    if (JS_IsException(result)) {
        ThrowPending(ctx);
    }
    if (JS_PromiseState(ctx, result) == JS_PROMISE_REJECTED) {
        JSValue reason = JS_PromiseResult(ctx, result);
        JS_FreeValue(ctx, result);
        JS_Throw(ctx, reason);
        ThrowPending(ctx);
    }
    JS_FreeValue(ctx, result);
}

Value Runtime::EvaluateModule(const std::filesystem::path& file) {
    Access access(this);
    // The canonical name is what an import of this file resolves to, so
    // evaluating it here and importing it from a script reach one module.
    const std::filesystem::path canonical = CanonicalPath(file);
    const std::string key = canonical.generic_string();
    auto cached = modules_.find(key);
    if (cached != modules_.end()) {
        return Value::Borrow(context_, cached->second.borrow());
    }

    std::string source;
    if (!ReadFile(canonical, &source)) {
        throw Exception("could not read module '" + key + "'", "");
    }
    JSValue module = CompileModule(context_, source, key);
    CheckResult(context_, module);
    if (JS_ResolveModule(context_, module) < 0) {
        JS_FreeValue(context_, module);
        ThrowPending(context_);
    }

    auto* definition = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(module));
    // JS_EvalFunction consumes the compiled module.
    ConsumeResult(context_, JS_EvalFunction(context_, module));

    JSValue namespace_value = JS_GetModuleNamespace(context_, definition);
    CheckResult(context_, namespace_value);
    modules_.emplace(key, Value::Borrow(context_, namespace_value));
    return Value(context_, namespace_value);
}

void Runtime::SetSharedNamespace(Value namespace_value) {
    shared_namespace_ = std::move(namespace_value);
}

Value Runtime::GetSharedExport(const std::string& name) {
    if (shared_namespace_.empty()) {
        return {};
    }
    Access access(this);
    return GetProperty(context_, shared_namespace_.borrow(), name.c_str());
}

int Runtime::Interrupt(JSContext* /*ctx*/, void* opaque) {
    auto* self = static_cast<Runtime*>(opaque);
    if (!self->deadline_armed_) {
        return 0;
    }
    return std::chrono::steady_clock::now() > self->deadline_ ? 1 : 0;
}

Runtime::Access::Access(Runtime* runtime) : runtime_(runtime) {
    runtime_->mutex_.lock();
    if (++runtime_->access_depth_ == 1) {
        // The stack top is thread bound and recorded at runtime creation.
        JS_UpdateStackTop(runtime_->runtime_);
        if (runtime_->timeout_.count() > 0) {
            runtime_->deadline_ =
                std::chrono::steady_clock::now() + runtime_->timeout_;
            runtime_->deadline_armed_ = true;
        }
    }
}

Runtime::Access::~Access() {
    if (--runtime_->access_depth_ == 0) {
        runtime_->deadline_armed_ = false;
    }
    runtime_->mutex_.unlock();
}

size_t Runtime::GarbageCollect() {
    Access access(this);
    JS_RunGC(runtime_);
    JSMemoryUsage usage = {};
    JS_ComputeMemoryUsage(runtime_, &usage);
    return static_cast<size_t>(usage.malloc_size);
}

Runtime::ComponentScope::ComponentScope(Runtime* runtime,
                                        const std::string& name)
    : runtime_(runtime), previous_(runtime->current_component_) {
    runtime_->current_component_ = &name;
}

Runtime::ComponentScope::~ComponentScope() {
    runtime_->current_component_ = previous_;
}

void Runtime::InstallConsole() {
    static const struct {
        const char* name;
        ConsoleLevel level;
    } kMethods[] = {
        {"log", ConsoleLevel::kInfo},    {"info", ConsoleLevel::kInfo},
        {"debug", ConsoleLevel::kInfo},  {"warn", ConsoleLevel::kWarn},
        {"error", ConsoleLevel::kError},
    };

    JSValue global = JS_GetGlobalObject(context_);
    JSValue console = JS_NewObject(context_);
    for (const auto& method : kMethods) {
        JS_SetPropertyStr(
            context_, console, method.name,
            JS_NewCFunctionMagic(context_, &Runtime::ConsoleWrite, method.name,
                                 1, JS_CFUNC_generic_magic,
                                 static_cast<int>(method.level)));
    }
    JS_SetPropertyStr(context_, global, "console", console);
    JS_FreeValue(context_, global);
}

JSValue Runtime::ConsoleWrite(JSContext* ctx,
                              JSValueConst /*this_value*/,
                              int argc,
                              JSValueConst* argv,
                              int magic) {
    return Guard(ctx, [&]() -> JSValue {
        auto* self =
            static_cast<Runtime*>(JS_GetRuntimeOpaque(JS_GetRuntime(ctx)));
        std::string text;
        for (int i = 0; i < argc; ++i) {
            if (i) {
                text += ' ';
            }
            text += FormatArgumentSafely(ctx, argv[i]);
        }
        self->WriteConsole(static_cast<ConsoleLevel>(magic), text);
        return JS_UNDEFINED;
    });
}

void Runtime::WriteConsole(ConsoleLevel level, const std::string& text) {
    std::string line = "js: ";
    if (current_component_ && !current_component_->empty()) {
        line += "'" + *current_component_ + "': ";
    }
    line += text;
    switch (level) {
        case ConsoleLevel::kError:
            LOG(ERROR) << line;
            break;
        case ConsoleLevel::kWarn:
            LOG(WARNING) << line;
            break;
        case ConsoleLevel::kInfo:
            LOG(INFO) << line;
            break;
    }
}

}  // namespace js
}  // namespace rime
