#pragma once

#include <quickjs.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "lib/js/atoms.h"
#include "lib/js/call.h"
#include "lib/js/value.h"

namespace rime {
class Engine;
namespace js {

struct Classes;

// Owns the JSRuntime and its single JSContext, resolves modules on disk and
// serialises every entry from C++ into JS.
class Runtime {
public:
    Runtime();
    ~Runtime();

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    // The runtime a context belongs to. Every context here comes from one of
    // these.
    static Runtime* From(JSContext* ctx);
    static Runtime* From(JSRuntime* runtime);

    JSContext* context() const { return context_; }
    JSAtom iterator_atom() const { return iterator_atom_; }
    // Symbol.dispose; JS_ATOM_NULL when the engine has none.
    JSAtom dispose_atom() const { return dispose_atom_; }
    const Atoms& atoms() const { return atoms_; }

    // Directories searched for bare module specifiers, in order. Each is
    // expected to hold `<root>/<name>.js` or `<root>/<name>/index.js`.
    void SetSearchPaths(std::vector<std::filesystem::path> roots);

    // The native classes registered on this runtime. Class ids belong to the
    // runtime, so they live here rather than in a static.
    void SetBindings(const Classes* bindings) { bindings_ = bindings; }
    const Classes* bindings() const { return bindings_; }

    // Maps a specifier to an existing file. Returns an empty path when nothing
    // matches, without reading anything.
    std::filesystem::path Resolve(const std::string& specifier) const;

    // A component's resolved file. `scoped` says the file came from the
    // schema directory, so the caller must prefix the identity with the schema
    // id.
    struct ComponentFile {
        std::filesystem::path file;
        bool scoped = false;
    };

    // Resolves a component specifier. A bare name (no path separator) is
    // looked up under <root>/<schema id>/ first, then under <root>. An
    // explicit path is resolved as before and is never schema-scoped.
    ComponentFile ResolveComponent(const std::string& specifier,
                                   const std::string& schema_id) const;

    // Evaluates a module file once and returns its namespace. Throws on any
    // script error, including an error thrown while the body runs.
    Value EvaluateModule(const std::filesystem::path& file);

    // Names that do not resolve to a file fall back to the exports of this
    // namespace, so a single rime.js can still hold several components.
    void SetSharedNamespace(Value namespace_value);
    // Returns an empty value when the namespace has no such export.
    Value GetSharedExport(const std::string& name);

    // Serialises access to the context and arms the execution deadline. Every
    // entry point from C++ into JS is wrapped in one of these.
    class Access {
    public:
        explicit Access(Runtime* runtime);
        ~Access();

        Access(const Access&) = delete;
        Access& operator=(const Access&) = delete;

        JSContext* context() const { return runtime_->context(); }
        Runtime* runtime() const { return runtime_; }

    private:
        Runtime* runtime_;
    };

    // Names the component whose code is currently running, so console output
    // can say where it came from. Scopes nest and restore the previous name.
    // The caller holds Access.
    class ComponentScope {
    public:
        // `name` must outlive the scope.
        ComponentScope(Runtime* runtime, const std::string& name);
        ~ComponentScope();

        ComponentScope(const ComponentScope&) = delete;
        ComponentScope& operator=(const ComponentScope&) = delete;

    private:
        Runtime* runtime_;
        const std::string* previous_ = nullptr;
    };

    // The calls in progress; host wrappers resolve their permissions here.
    CallStack& calls() { return calls_; }

    // The object behind engine.shared. Every component of an engine retains
    // it while it loads and releases it when it is destroyed, so the object
    // lives exactly as long as the engine still has components. The token
    // returned here tells a late release from an engine whose address was
    // reused.
    uint64_t RetainShared(Engine* engine);
    // The object of a retained engine. The caller owns the reference.
    JSValue SharedObject(Engine* engine);
    void ReleaseShared(Engine* engine, uint64_t token);

    // Runs a full GC and reports how many bytes the runtime holds afterwards.
    // Used to check that component lifecycles release what they take.
    size_t GarbageCollect();

private:
    // Console methods differ only in the level they log at. The engine has no
    // debug level, so debug/info/log share one.
    enum class ConsoleLevel { kInfo, kWarn, kError };

    static JSValue ConsoleWrite(JSContext* ctx,
                                JSValueConst this_value,
                                int argc,
                                JSValueConst* argv,
                                int magic);
    void InstallConsole();
    void InitAtoms();
    void FreeAtoms();
    void ReleaseRuntime();
    void WriteConsole(ConsoleLevel level, const std::string& text);

    static JSModuleDef* ModuleLoader(JSContext* ctx,
                                     const char* name,
                                     void* opaque,
                                     JSValueConst attributes);
    static char* NormalizeModule(JSContext* ctx,
                                 const char* base,
                                 const char* name,
                                 void* opaque);
    static int Interrupt(JSContext* ctx, void* opaque);

    JSModuleDef* LoadModule(JSContext* ctx, const char* name);
    JSValue CompileModule(JSContext* ctx,
                          const std::string& source,
                          const std::string& filename);
    // Frees a module evaluation result, throwing when the module failed either
    // by exception or by rejecting the promise it returns.
    void ConsumeResult(JSContext* ctx, JSValue result);

    JSRuntime* runtime_ = nullptr;
    JSContext* context_ = nullptr;
    JSAtom iterator_atom_ = JS_ATOM_NULL;
    JSAtom dispose_atom_ = JS_ATOM_NULL;
    Atoms atoms_;
    std::vector<std::filesystem::path> search_paths_;
    struct SharedState {
        JSValue object = JS_UNDEFINED;
        uint64_t token = 0;
        size_t refs = 0;
    };
    std::map<Engine*, SharedState> shared_objects_;
    uint64_t next_shared_token_ = 1;
    const Classes* bindings_ = nullptr;
    std::map<std::string, Value> modules_;
    Value shared_namespace_;
    // Borrowed from the active ComponentScope; null outside a component.
    const std::string* current_component_ = nullptr;
    CallStack calls_;

    std::recursive_mutex mutex_;
    int access_depth_ = 0;
    bool deadline_armed_ = false;
    std::chrono::steady_clock::time_point deadline_;
    std::chrono::milliseconds timeout_{0};
};

}  // namespace js
}  // namespace rime
