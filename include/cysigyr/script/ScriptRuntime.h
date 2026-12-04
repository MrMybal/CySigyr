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
#include <vector>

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

/// Execution context of a script: an isolation domain with its own ScriptLimits (gameplay, one per sandboxed mod,
/// editor tooling, ...). Chosen by the host when it loads a script; the runtime enforces it. Context 0 is the
/// default context, whose limits are ScriptHost::setLimits. A context without limits of its own runs under the
/// default context's limits.
using ScriptContextId = u32;
inline constexpr ScriptContextId kDefaultScriptContext = 0;

struct ScriptLoadRequest {
    std::string_view virtualPath;
    cysokl::ByteSpan payload;
    ScriptSourceKind kind = ScriptSourceKind::TextSource;
    ModuleId ownerModule = kDefaultModuleId;
    /// Context the module runs in. Every export of the module, and every ScriptCallable it hands out, runs under
    /// the limits of this context, whoever calls it. A runtime without ScriptRuntimeCapabilities::ExecutionContexts
    /// only accepts kDefaultScriptContext (ScriptHost refuses any other with NotSupported).
    ScriptContextId context = kDefaultScriptContext;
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
    /// Enforces per-context limits (ScriptLoadRequest::context, setContextLimits).
    ExecutionContexts = 1u << 7,
    /// Asynchronous debugging (IScriptDebugHook::onStopped, debugResume/debugPause, inspection requests).
    AsyncDebugging = 1u << 8,
    Pause = 1u << 9,                  ///< debugPause stops a running thread.
    ConditionalBreakpoints = 1u << 10, ///< ScriptBreakpoint::condition.
    HitCounts = 1u << 11,             ///< ScriptBreakpoint::hitCondition.
    LogPoints = 1u << 12,             ///< ScriptBreakpoint::logMessage.
    ExceptionBreakpoints = 1u << 13,  ///< setExceptionBreakMode.
    Evaluate = 1u << 14,              ///< evaluate.
    Variables = 1u << 15,             ///< scopes / variables.
    Columns = 1u << 16,               ///< Breakpoints and frames carry columns.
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

    // --- Execution contexts (ScriptRuntimeCapabilities::ExecutionContexts) ------------------------------------
    // Appended after the 0.1 virtuals. The defaults keep a 0.2 runtime that ignores contexts correct: the default
    // context is setLimits, and ScriptHost never hands such a runtime another context.

    /// Limits of `context`. ScriptHost calls it on registration for every context it knows, and on every change.
    virtual void setContextLimits(ScriptContextId context, const ScriptLimits& limits) {
        if (context == kDefaultScriptContext) {
            setLimits(limits);
        }
    }

    /// `context` has no limits of its own anymore: it runs under the default context's limits.
    virtual void clearContextLimits(ScriptContextId context) noexcept { CY_UNUSED(context); }

    // --- Asynchronous debugging (ScriptRuntimeCapabilities::AsyncDebugging, see ScriptDebug.h) -----------------
    // Every request may come from any thread while the target thread is parked. Defaults: NotSupported.

    /// Resumes a parked thread (or kAllScriptThreads) with `action`.
    [[nodiscard]] virtual cysokl::Status debugResume(ScriptThreadId thread, ScriptDebugAction action) {
        CY_UNUSED(thread);
        CY_UNUSED(action);
        return notSupported();
    }

    /// Asks a running thread (or kAllScriptThreads) to stop at its next safe point (ScriptStopReason::Pause).
    [[nodiscard]] virtual cysokl::Status debugPause(ScriptThreadId thread) {
        CY_UNUSED(thread);
        return notSupported();
    }

    [[nodiscard]] virtual cysokl::Result<std::vector<ScriptDebugThread>> debugThreads() { return notSupported(); }

    /// Frames of a parked thread, innermost first, starting at `startFrame` (at most `maxFrames`, 0 = all).
    [[nodiscard]] virtual cysokl::Result<std::vector<ScriptStackFrame>> stackTrace(ScriptThreadId thread,
                                                                                   u32 startFrame, u32 maxFrames) {
        CY_UNUSED(thread);
        CY_UNUSED(startFrame);
        CY_UNUSED(maxFrames);
        return notSupported();
    }

    [[nodiscard]] virtual cysokl::Result<std::vector<ScriptDebugScope>> scopes(u64 frameId) {
        CY_UNUSED(frameId);
        return notSupported();
    }

    /// Children of `variablesReference`, from `start` (at most `count`, 0 = all).
    [[nodiscard]] virtual cysokl::Result<std::vector<ScriptDebugVariable>> variables(u64 variablesReference,
                                                                                     u32 start, u32 count) {
        CY_UNUSED(variablesReference);
        CY_UNUSED(start);
        CY_UNUSED(count);
        return notSupported();
    }

    /// Evaluates `expression` in frame `frameId` of a parked thread (0 = global scope). Runs under the limits of the
    /// frame's context.
    [[nodiscard]] virtual cysokl::Result<ScriptDebugVariable> evaluate(u64 frameId, std::string_view expression) {
        CY_UNUSED(frameId);
        CY_UNUSED(expression);
        return notSupported();
    }

    /// Replaces every breakpoint of `virtualPath` (DAP setBreakpoints semantics); one status per breakpoint.
    [[nodiscard]] virtual cysokl::Result<std::vector<ScriptBreakpointStatus>> setSourceBreakpoints(
        std::string_view virtualPath, cysokl::Span<const ScriptBreakpoint> breakpoints) {
        CY_UNUSED(virtualPath);
        CY_UNUSED(breakpoints);
        return notSupported();
    }

    [[nodiscard]] virtual cysokl::Status setExceptionBreakMode(ScriptExceptionBreakMode mode) {
        CY_UNUSED(mode);
        return notSupported();
    }

protected:
    [[nodiscard]] static cysokl::Status notSupported() noexcept {
        return cysokl::Status(cysokl::ErrorCode::NotSupported, "Not supported by this script runtime");
    }
};

} // namespace cysigyr
