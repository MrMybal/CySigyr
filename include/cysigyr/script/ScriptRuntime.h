// CySigyr - ScriptRuntime.h
// Language-agnostic IScriptRuntime interface for external scripting plugins (Luau, C#, AngelScript,
// WASM, Nodal). CySigyr embeds ZERO scripting languages; plugins implement this interface.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysigyr/reflect/TypeRegistry.h"
#include "cysigyr/script/ScriptDebug.h"
#include "cysigyr/script/ScriptLimits.h"
#include "cysokl/containers/Span.h"
#include "cysokl/types/BitFlags.h"
#include "cysokl/types/Status.h"

#include <compare>
#include <string_view>

namespace cysigyr {

/// Opaque handle to a loaded script module inside a specific IScriptRuntime. 0 is invalid.
class ScriptModuleHandle {
public:
    constexpr ScriptModuleHandle() noexcept = default;
    constexpr explicit ScriptModuleHandle(u64 value) noexcept : value_(value) {}

    [[nodiscard]] constexpr u64 value() const noexcept { return value_; }
    [[nodiscard]] constexpr bool isValid() const noexcept { return value_ != 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return value_ != 0; }

    friend constexpr bool operator==(ScriptModuleHandle, ScriptModuleHandle) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(ScriptModuleHandle a, ScriptModuleHandle b) noexcept {
        return a.value_ <=> b.value_;
    }

private:
    u64 value_ = 0;
};

static_assert(sizeof(ScriptModuleHandle) == 8 && std::is_trivially_copyable_v<ScriptModuleHandle>);

enum class ScriptSourceKind : u8 {
    TextSource = 0,
    PrecompiledBytecode,
    GraphJson,
};

struct ScriptLoadRequest {
    std::string_view virtualPath;
    cysokl::ByteSpan payload;
    ScriptSourceKind kind = ScriptSourceKind::TextSource;
    ModuleId ownerModule = kDefaultModuleId;
};

enum class ScriptRuntimeCapabilities : u32 {
    None = 0,
    HotReload = 1u << 0,
    Bytecode = 1u << 1,
    Breakpoints = 1u << 2,
    NodeDebugging = 1u << 3,
    MemoryQuotas = 1u << 4,
    InstructionQuotas = 1u << 5,
    MultiThreaded = 1u << 6,
};
CY_ENABLE_BITFLAGS(ScriptRuntimeCapabilities);

/// Pure virtual contract implemented by every external scripting language plugin.
class IScriptRuntime {
public:
    virtual ~IScriptRuntime() = default;

    /// Canonical lowercase runtime identifier: "luau", "csharp", "angelscript", "wasm", "nodal", ...
    [[nodiscard]] virtual std::string_view runtimeName() const noexcept = 0;

    /// Primary file extension handled by this runtime (with leading dot, e.g. ".luau", ".cs", ".nodal").
    [[nodiscard]] virtual std::string_view fileExtension() const noexcept = 0;

    [[nodiscard]] virtual ScriptRuntimeCapabilities capabilities() const noexcept = 0;

    /// Binds this runtime to the host's TypeRegistry (called once by ScriptHost).
    [[nodiscard]] virtual cysokl::Status initialize(TypeRegistry& registry) = 0;

    /// Unloads all scripts and releases VM resources cleanly.
    virtual void shutdown() noexcept = 0;

    [[nodiscard]] virtual cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest& request) = 0;

    [[nodiscard]] virtual cysokl::Status hotReloadScript(ScriptModuleHandle handle,
                                                         const ScriptLoadRequest& request) = 0;

    [[nodiscard]] virtual cysokl::Status unloadScript(ScriptModuleHandle handle) = 0;

    virtual void tick(f32 deltaSeconds) = 0;

    [[nodiscard]] virtual cysokl::Result<Variant> invokeExport(ScriptModuleHandle handle,
                                                               std::string_view exportName,
                                                               cysokl::Span<const Variant> args = {}) = 0;

    virtual void setLimits(const ScriptLimits& limits) noexcept = 0;
    virtual void setDebugHook(IScriptDebugHook* hook) noexcept = 0;

    virtual void addBreakpoint(const ScriptBreakpoint& bp) { CY_UNUSED(bp); }
    virtual void clearBreakpoints() noexcept {}

    /// Called automatically by ScriptHost when a C++ DLL/module unregisters from TypeRegistry.
    /// Runtimes MUST invalidate any cached TypeMeta/FieldMeta/MethodMeta pointers from `moduleId`.
    virtual void onModuleUnregistered(ModuleId moduleId) noexcept = 0;

    [[nodiscard]] virtual ScriptRuntimeStats stats() const noexcept = 0;
};

} // namespace cysigyr
