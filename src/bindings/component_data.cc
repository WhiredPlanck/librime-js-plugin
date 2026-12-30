#include "bindings/component_data.h"

#include <rime/engine.h>
#include <rime/schema.h>
#include <rime/service.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "bindings/handle.h"
#include "bindings/rime_module.h"
#include "lib/js/class.h"
#include "lib/js/runtime.h"
#include "lib/js/value.h"

namespace rime {
namespace js {
namespace {

struct ComponentData {
    std::filesystem::path directory;
    // The shared js-data directory. `directory` must resolve inside it, and
    // every file operation must resolve inside `directory` itself.
    std::filesystem::path root;
};

std::string ProcessId() {
#ifdef _WIN32
    return std::to_string(_getpid());
#else
    return std::to_string(getpid());
#endif
}

std::string TemporaryName() {
    static std::atomic<uint64_t> counter{0};
    const uint64_t stamp = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    return "write-" + ProcessId() + "-" + std::to_string(stamp) + "-" +
           std::to_string(counter.fetch_add(1));
}

void ValidateSegment(std::string_view segment, const char* what) {
    if (segment.empty()) {
        throw Exception(std::string(what) + " must not be empty", "");
    }
    if (segment == "." || segment == "..") {
        throw Exception(std::string(what) + " must not be . or ..", "");
    }
    for (const char character : segment) {
        if (character == '/' || character == '\\' || character == '\0' ||
            character == ':') {
            throw Exception(std::string(what) + " must be a plain path segment",
                            "");
        }
    }
}

std::filesystem::path ParseRelativePath(const std::string& name,
                                        const char* operation) {
    if (name.empty()) {
        throw Exception(std::string(operation) + " requires a file name", "");
    }
    if (name.front() == '/' || name.front() == '\\') {
        throw Exception(std::string(operation) +
                            " requires a relative path inside the component "
                            "data directory",
                        "");
    }
    std::filesystem::path relative;
    size_t start = 0;
    while (start <= name.size()) {
        const size_t slash = name.find('/', start);
        const size_t end = slash == std::string::npos ? name.size() : slash;
        const std::string_view part(name.data() + start, end - start);
        if (part.empty()) {
            throw Exception(std::string(operation) +
                                " path must not contain empty components",
                            "");
        }
        if (part == ".tmp") {
            throw Exception(std::string(operation) +
                                " path uses the reserved .tmp directory",
                            "");
        }
        ValidateSegment(part, "file name");
        relative /= std::string(part);
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }
    return relative;
}

std::string ParsePrefix(const std::string& prefix) {
    if (prefix.empty()) {
        return {};
    }
    if (prefix.front() == '/' || prefix.front() == '\\') {
        throw Exception("list prefix must be relative", "");
    }
    std::string normalized;
    size_t start = 0;
    while (start < prefix.size()) {
        const size_t slash = prefix.find('/', start);
        const size_t end = slash == std::string::npos ? prefix.size() : slash;
        const std::string_view part(prefix.data() + start, end - start);
        if (part.empty()) {
            throw Exception("list prefix must not contain empty components",
                            "");
        }
        if (part == ".tmp") {
            throw Exception("list prefix uses the reserved .tmp directory", "");
        }
        ValidateSegment(part, "list prefix");
        if (!normalized.empty()) {
            normalized += '/';
        }
        normalized.append(part);
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }
    if (prefix.back() == '/') {
        normalized += '/';
    }
    return normalized;
}

bool IsWithin(const std::filesystem::path& parent,
              const std::filesystem::path& child) {
    auto parent_part = parent.begin();
    auto child_part = child.begin();
    for (; parent_part != parent.end(); ++parent_part, ++child_part) {
        if (child_part == child.end() || *parent_part != *child_part) {
            return false;
        }
    }
    return true;
}

std::filesystem::path CanonicalRoot(const ComponentData& data) {
    std::error_code error;
    const std::filesystem::path root =
        std::filesystem::weakly_canonical(data.root, error);
    if (error) {
        throw Exception("cannot resolve the component data directory", "");
    }
    return root;
}

std::filesystem::path CanonicalDirectory(const ComponentData& data) {
    const std::filesystem::path root = CanonicalRoot(data);
    const std::filesystem::path relative =
        data.directory.lexically_relative(data.root);
    const std::filesystem::path expected = (root / relative).lexically_normal();
    std::error_code error;
    const std::filesystem::path directory =
        std::filesystem::weakly_canonical(data.directory, error);
    if (error || relative.empty() || !IsWithin(root, directory) ||
        directory != expected) {
        throw Exception("component data directory is outside its boundary", "");
    }
    return directory;
}

std::filesystem::path ResolveFile(const ComponentData& data,
                                  const std::string& name,
                                  const char* operation) {
    const std::filesystem::path relative = ParseRelativePath(name, operation);
    const std::filesystem::path target = data.directory / relative;
    const std::filesystem::path directory = CanonicalDirectory(data);
    std::error_code error;
    const std::filesystem::path resolved =
        std::filesystem::weakly_canonical(target, error);
    if (error || !IsWithin(directory, resolved)) {
        throw Exception(
            std::string(operation) +
                " path must stay inside the component data directory",
            "");
    }
    return target;
}

ComponentData Self(JSContext* ctx, JSValueConst this_value) {
    return UnwrapHandle<ComponentData>(
        ctx, this_value, Bindings(ctx).component_data, "componentData");
}

std::optional<std::string> ReadFile(const std::filesystem::path& target,
                                    const std::string& name) {
    std::error_code error;
    const bool present = std::filesystem::exists(target, error);
    if (error) {
        throw Exception("cannot inspect '" + name + "'", "");
    }
    if (!present) {
        return std::nullopt;
    }
    const std::filesystem::file_status status =
        std::filesystem::status(target, error);
    if (error) {
        throw Exception("cannot inspect '" + name + "'", "");
    }
    if (!std::filesystem::is_regular_file(status)) {
        throw Exception("'" + name + "' is not a file", "");
    }
    std::ifstream input(target, std::ios::binary);
    if (!input) {
        throw Exception("cannot read '" + name + "'", "");
    }
    std::string bytes((std::istreambuf_iterator<char>(input)),
                      std::istreambuf_iterator<char>());
    if (input.bad()) {
        throw Exception("cannot read '" + name + "'", "");
    }
    return bytes;
}

void WriteFileAtomically(const ComponentData& data,
                         const std::filesystem::path& target,
                         const std::string& name,
                         std::string_view bytes) {
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (error) {
        throw Exception("cannot create a directory for '" + name + "'", "");
    }
    const std::filesystem::path temporary_directory = data.directory / ".tmp";
    std::filesystem::create_directories(temporary_directory, error);
    if (error) {
        throw Exception("cannot prepare the component data directory", "");
    }
    const std::filesystem::path directory = CanonicalDirectory(data);
    const std::filesystem::path resolved_directory =
        std::filesystem::weakly_canonical(temporary_directory, error);
    if (error || !IsWithin(directory, resolved_directory)) {
        throw Exception(
            "component data temporary directory is outside its boundary", "");
    }
    const std::filesystem::path temporary =
        temporary_directory / TemporaryName();
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            throw Exception("cannot write '" + name + "'", "");
        }
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!output) {
            output.close();
            std::filesystem::remove(temporary, error);
            throw Exception("cannot write '" + name + "'", "");
        }
    }
    std::filesystem::rename(temporary, target, error);
    if (error) {
        std::filesystem::remove(temporary, error);
        throw Exception("cannot replace '" + name + "'", "");
    }
}

bool IsValidUtf8(std::string_view text) {
    size_t index = 0;
    while (index < text.size()) {
        const auto first = static_cast<unsigned char>(text[index]);
        if (first < 0x80) {
            ++index;
            continue;
        }
        size_t length = 0;
        uint32_t code_point = 0;
        if ((first & 0xe0) == 0xc0) {
            length = 2;
            code_point = first & 0x1f;
        } else if ((first & 0xf0) == 0xe0) {
            length = 3;
            code_point = first & 0x0f;
        } else if ((first & 0xf8) == 0xf0) {
            length = 4;
            code_point = first & 0x07;
        } else {
            return false;
        }
        if (index + length > text.size()) {
            return false;
        }
        for (size_t offset = 1; offset < length; ++offset) {
            const auto next = static_cast<unsigned char>(text[index + offset]);
            if ((next & 0xc0) != 0x80) {
                return false;
            }
            code_point = (code_point << 6) | (next & 0x3f);
        }
        if ((length == 2 && code_point < 0x80) ||
            (length == 3 && code_point < 0x800) ||
            (length == 4 && code_point < 0x10000) || code_point > 0x10ffff ||
            (code_point >= 0xd800 && code_point <= 0xdfff)) {
            return false;
        }
        index += length;
    }
    return true;
}

std::string BytesFromValue(JSContext* ctx, JSValueConst value) {
    if (JS_IsArrayBuffer(value)) {
        size_t size = 0;
        uint8_t* data = JS_GetArrayBuffer(ctx, &size, value);
        if (!data) {
            if (JS_HasException(ctx)) {
                ThrowPending(ctx);
            }
            return {};
        }
        return std::string(reinterpret_cast<const char*>(data), size);
    }
    if (JS_GetTypedArrayType(value) == JS_TYPED_ARRAY_UINT8) {
        size_t offset = 0;
        size_t length = 0;
        const Value buffer(
            ctx, JS_GetTypedArrayBuffer(ctx, value, &offset, &length, nullptr));
        CheckResult(ctx, buffer.get());
        size_t size = 0;
        uint8_t* data = JS_GetArrayBuffer(ctx, &size, buffer.get());
        if (!data) {
            if (JS_HasException(ctx)) {
                ThrowPending(ctx);
            }
            return {};
        }
        if (offset > size || length > size - offset) {
            throw Exception("writeBytes Uint8Array is outside its buffer", "");
        }
        return std::string(reinterpret_cast<const char*>(data) + offset,
                           length);
    }
    throw Exception("writeBytes requires a Uint8Array or ArrayBuffer", "");
}

JSValue List(JSContext* ctx,
             JSValueConst self,
             int argc,
             JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        std::string prefix;
        if (argc > 0 && !JS_IsUndefined(argv[0]) && !JS_IsNull(argv[0])) {
            if (!JS_IsString(argv[0])) {
                return JS_ThrowTypeError(ctx, "list prefix must be a string");
            }
            prefix = ParsePrefix(ToString(ctx, argv[0]));
        }
        const ComponentData data = Self(ctx, self);
        std::error_code error;
        const std::filesystem::path directory = CanonicalDirectory(data);
        if (!std::filesystem::exists(directory, error)) {
            if (error) {
                throw Exception("cannot read the component data directory", "");
            }
            return NewArray(ctx).release();
        }
        if (!std::filesystem::is_directory(directory, error)) {
            if (error) {
                throw Exception("cannot read the component data directory", "");
            }
            throw Exception("component data path is not a directory", "");
        }

        std::vector<std::string> files;
        std::filesystem::recursive_directory_iterator iterator(
            directory, std::filesystem::directory_options::none, error);
        if (error) {
            throw Exception("cannot read the component data directory", "");
        }
        const std::filesystem::recursive_directory_iterator end;
        for (; iterator != end; iterator.increment(error)) {
            if (error) {
                throw Exception("cannot read the component data directory", "");
            }
            const std::filesystem::file_status status =
                iterator->symlink_status(error);
            if (error) {
                throw Exception("cannot inspect a component data entry", "");
            }
            const std::filesystem::path relative =
                std::filesystem::relative(iterator->path(), directory, error);
            if (error) {
                throw Exception("cannot resolve a component data entry", "");
            }
            const std::string path_text = relative.generic_string();
            if (path_text == ".tmp" || path_text.rfind(".tmp/", 0) == 0) {
                if (std::filesystem::is_directory(status)) {
                    iterator.disable_recursion_pending();
                }
                continue;
            }
            if (status.type() != std::filesystem::file_type::regular) {
                continue;
            }
            if (!prefix.empty() && path_text.rfind(prefix, 0) != 0) {
                continue;
            }
            files.push_back(path_text);
        }
        std::sort(files.begin(), files.end());

        Value result = NewArray(ctx);
        uint32_t index = 0;
        for (const auto& file : files) {
            Value text = NewString(ctx, file);
            SetElement(ctx, result.get(), index++, text.get());
        }
        return result.release();
    });
}

JSValue Exists(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1 || !JS_IsString(argv[0])) {
            return JS_ThrowTypeError(ctx, "exists requires a file name string");
        }
        const ComponentData data = Self(ctx, self);
        const std::string name = ToString(ctx, argv[0]);
        const std::filesystem::path target = ResolveFile(data, name, "exists");
        std::error_code error;
        const bool present = std::filesystem::exists(target, error);
        if (error) {
            throw Exception("cannot inspect '" + name + "'", "");
        }
        if (!present) {
            return JS_NewBool(ctx, false);
        }
        const std::filesystem::file_status status =
            std::filesystem::status(target, error);
        if (error) {
            throw Exception("cannot inspect '" + name + "'", "");
        }
        return JS_NewBool(ctx, std::filesystem::is_regular_file(status));
    });
}

JSValue ReadText(JSContext* ctx,
                 JSValueConst self,
                 int argc,
                 JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1 || !JS_IsString(argv[0])) {
            return JS_ThrowTypeError(ctx,
                                     "readText requires a file name string");
        }
        const ComponentData data = Self(ctx, self);
        const std::string name = ToString(ctx, argv[0]);
        const std::filesystem::path target =
            ResolveFile(data, name, "readText");
        const std::optional<std::string> bytes = ReadFile(target, name);
        if (!bytes) {
            return JS_NULL;
        }
        if (!IsValidUtf8(*bytes)) {
            throw Exception("'" + name + "' is not valid UTF-8", "");
        }
        return NewString(ctx, *bytes).release();
    });
}

JSValue WriteText(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2 || !JS_IsString(argv[0]) || !JS_IsString(argv[1])) {
            return JS_ThrowTypeError(
                ctx, "writeText requires a file name and text strings");
        }
        const ComponentData data = Self(ctx, self);
        const std::string name = ToString(ctx, argv[0]);
        const std::string text = ToString(ctx, argv[1]);
        const std::filesystem::path target =
            ResolveFile(data, name, "writeText");
        WriteFileAtomically(data, target, name, text);
        return JS_UNDEFINED;
    });
}

JSValue ReadBytes(JSContext* ctx,
                  JSValueConst self,
                  int argc,
                  JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1 || !JS_IsString(argv[0])) {
            return JS_ThrowTypeError(ctx,
                                     "readBytes requires a file name string");
        }
        const ComponentData data = Self(ctx, self);
        const std::string name = ToString(ctx, argv[0]);
        const std::filesystem::path target =
            ResolveFile(data, name, "readBytes");
        const std::optional<std::string> bytes = ReadFile(target, name);
        if (!bytes) {
            return JS_NULL;
        }
        Value result(ctx,
                     JS_NewUint8ArrayCopy(
                         ctx, reinterpret_cast<const uint8_t*>(bytes->data()),
                         bytes->size()));
        CheckResult(ctx, result.get());
        return result.release();
    });
}

JSValue WriteBytes(JSContext* ctx,
                   JSValueConst self,
                   int argc,
                   JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2 || !JS_IsString(argv[0])) {
            return JS_ThrowTypeError(
                ctx, "writeBytes requires a file name and bytes");
        }
        if (!JS_IsArrayBuffer(argv[1]) &&
            JS_GetTypedArrayType(argv[1]) != JS_TYPED_ARRAY_UINT8) {
            return JS_ThrowTypeError(
                ctx, "writeBytes requires a Uint8Array or ArrayBuffer");
        }
        const ComponentData data = Self(ctx, self);
        const std::string name = ToString(ctx, argv[0]);
        const std::string bytes = BytesFromValue(ctx, argv[1]);
        const std::filesystem::path target =
            ResolveFile(data, name, "writeBytes");
        WriteFileAtomically(data, target, name, bytes);
        return JS_UNDEFINED;
    });
}

JSValue Remove(JSContext* ctx,
               JSValueConst self,
               int argc,
               JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 1 || !JS_IsString(argv[0])) {
            return JS_ThrowTypeError(ctx, "remove requires a file name string");
        }
        const ComponentData data = Self(ctx, self);
        const std::string name = ToString(ctx, argv[0]);
        const std::filesystem::path target = ResolveFile(data, name, "remove");
        std::error_code error;
        const bool present = std::filesystem::exists(target, error);
        if (error) {
            throw Exception("cannot inspect '" + name + "'", "");
        }
        if (!present) {
            return JS_NewBool(ctx, false);
        }
        const std::filesystem::file_status status =
            std::filesystem::status(target, error);
        if (error) {
            throw Exception("cannot inspect '" + name + "'", "");
        }
        if (!std::filesystem::is_regular_file(status)) {
            throw Exception("'" + name + "' is not a file", "");
        }
        const bool removed = std::filesystem::remove(target, error);
        if (error) {
            throw Exception("cannot remove '" + name + "'", "");
        }
        return JS_NewBool(ctx, removed);
    });
}

}  // namespace

void RegisterComponentData(JSContext* ctx, JSClassID* class_id) {
    static const Method kMethods[] = {
        {"list", List, 1},           {"exists", Exists, 1},
        {"readText", ReadText, 1},   {"writeText", WriteText, 2},
        {"readBytes", ReadBytes, 1}, {"writeBytes", WriteBytes, 2},
        {"remove", Remove, 1},
    };
    DefineClass(ctx, "ComponentData", class_id, kMethods,
                sizeof(kMethods) / sizeof(kMethods[0]),
                DestroyHandle<ComponentData>);
}

JSValue ComponentDataFactory(JSContext* ctx,
                             JSValueConst /*this_value*/,
                             int argc,
                             JSValueConst* argv) noexcept {
    return Guard(ctx, [&] {
        if (argc < 2) {
            return JS_ThrowTypeError(
                ctx, "componentData requires an engine and options");
        }
        if (!JS_IsObject(argv[0])) {
            return JS_ThrowTypeError(ctx, "componentData requires an engine");
        }
        if (!JS_IsObject(argv[1])) {
            return JS_ThrowTypeError(ctx,
                                     "componentData options must be an object");
        }
        Engine* engine =
            UnwrapHandle<Engine*>(ctx, argv[0], Bindings(ctx).engine, "engine");
        const Value name_value = GetProperty(ctx, argv[1], "name");
        if (!JS_IsString(name_value.get())) {
            return JS_ThrowTypeError(ctx,
                                     "componentData requires a name string");
        }
        const std::string name = ToString(ctx, name_value.get());
        ValidateSegment(name, "componentData name");

        std::string scope = "schema";
        const Value scope_value = GetProperty(ctx, argv[1], "scope");
        if (!JS_IsUndefined(scope_value.get()) &&
            !JS_IsNull(scope_value.get())) {
            if (!JS_IsString(scope_value.get())) {
                return JS_ThrowTypeError(
                    ctx, "componentData scope must be \"schema\" or \"user\"");
            }
            scope = ToString(ctx, scope_value.get());
            if (scope != "schema" && scope != "user") {
                return JS_ThrowTypeError(
                    ctx, "componentData scope must be \"schema\" or \"user\"");
            }
        }

        const std::filesystem::path root =
            Service::instance().deployer().user_data_dir / "js-data";
        std::filesystem::path directory;
        if (scope == "schema") {
            const Schema* schema = engine->schema();
            if (!schema) {
                throw Exception(
                    "componentData requires an active schema for schema scope",
                    "");
            }
            const std::string schema_id = schema->schema_id();
            ValidateSegment(schema_id, "schema id");
            directory = root / "schema" / schema_id / name;
        } else {
            directory = root / "user" / name;
        }
        return WrapHandle(ctx, Bindings(ctx).component_data,
                          ComponentData{directory, root},
                          Runtime::From(ctx)->calls().FrameLease(),
                          "componentData")
            .release();
    });
}

}  // namespace js
}  // namespace rime
