#include "lib/js/runtime.h"

#include <quickjs-libc.h>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

namespace rime {
namespace js {

namespace {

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

// Defaults keep the plugin's behaviour unchanged; both knobs only take effect
// when the matching environment variable is set.
std::chrono::milliseconds TimeoutFromEnvironment() {
    const char* value = std::getenv("RIME_QUICKJS_TIMEOUT_MS");
    if (!value) {
        return std::chrono::milliseconds(0);
    }
    return std::chrono::milliseconds(std::atoi(value));
}

size_t MemoryLimitFromEnvironment() {
    const char* value = std::getenv("RIME_QUICKJS_MEMORY_MB");
    if (!value) {
        return 0;
    }
    return static_cast<size_t>(std::atoi(value)) * 1024 * 1024;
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
    JS_SetModuleLoaderFunc2(runtime_, nullptr, &Runtime::ModuleLoader, nullptr,
                            nullptr);

    context_ = JS_NewContext(runtime_);
    if (!context_) {
        js_std_free_handlers(runtime_);
        JS_FreeRuntime(runtime_);
        runtime_ = nullptr;
        throw Exception("cannot create JavaScript context", "");
    }
    js_init_module_std(context_, "std");
    js_init_module_os(context_, "os");

    // The iterator protocol is identified by a well-known symbol; its atom is
    // needed to drive script iterables from C++.
    JSValue global = JS_GetGlobalObject(context_);
    JSValue symbol = JS_GetPropertyStr(context_, global, "Symbol");
    JSValue iterator = JS_GetPropertyStr(context_, symbol, "iterator");
    if (!JS_IsException(iterator)) {
        iterator_atom_ = JS_ValueToAtom(context_, iterator);
    }
    JS_FreeValue(context_, iterator);
    JS_FreeValue(context_, symbol);
    JS_FreeValue(context_, global);
}

Runtime::~Runtime() {
    legacy_namespace_.Reset();
    modules_.clear();
    if (context_) {
        if (iterator_atom_ != JS_ATOM_NULL) {
            JS_FreeAtom(context_, iterator_atom_);
        }
        JS_FreeContext(context_);
    }
    if (runtime_) {
        js_std_free_handlers(runtime_);
        JS_FreeRuntime(runtime_);
    }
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
    const bool explicit_path = given.is_absolute() ||
                               specifier.rfind("./", 0) == 0 ||
                               specifier.rfind("../", 0) == 0;
    if (explicit_path) {
        return std::filesystem::is_regular_file(given, error)
                   ? std::filesystem::weakly_canonical(given, error)
                   : std::filesystem::path();
    }

    for (const auto& root : search_paths_) {
        std::vector<std::filesystem::path> candidates{
            root / specifier,
            root / (specifier + ".js"),
            root / specifier / "index.js",
        };
        for (const auto& candidate : candidates) {
            if (std::filesystem::is_regular_file(candidate, error)) {
                return std::filesystem::weakly_canonical(candidate, error);
            }
        }
    }
    return {};
}

JSModuleDef* Runtime::ModuleLoader(JSContext* ctx,
                                   const char* name,
                                   void* /*opaque*/,
                                   JSValueConst /*attributes*/) {
    auto* self = static_cast<Runtime*>(JS_GetRuntimeOpaque(JS_GetRuntime(ctx)));
    return self->LoadModule(ctx, name);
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
    JSValue module = CompileModule(ctx, source, file.string());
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
    const std::string key = file.string();
    auto cached = modules_.find(key);
    if (cached != modules_.end()) {
        return Value::Borrow(context_, cached->second.borrow());
    }

    std::string source;
    if (!ReadFile(file, &source)) {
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

void Runtime::SetLegacyNamespace(Value namespace_value) {
    legacy_namespace_ = std::move(namespace_value);
}

Value Runtime::GetLegacyExport(const std::string& name) {
    if (legacy_namespace_.empty()) {
        return {};
    }
    Access access(this);
    return GetProperty(context_, legacy_namespace_.borrow(), name.c_str());
}

int Runtime::Interrupt(JSRuntime* /*runtime*/, void* opaque) {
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

}  // namespace js
}  // namespace rime
