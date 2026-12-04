// CySigyr - ScriptHost.h
// Multi-runtime host managing several IScriptRuntime plugins simultaneously (e.g. Luau + C# + Nodal),
// routing script loads by runtime name or extension and forwarding Hot-Reload module invalidations.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"
#include "cysigyr/core/Version.h"
#include "cysigyr/reflect/TypeRegistry.h"
#include "cysigyr/script/ScriptRuntime.h"

#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

namespace cysigyr {

/// Host-level script handle identifying both the owning runtime slot and the runtime's local handle.
struct HostScriptHandle {
    u32 runtimeIndex = 0;
    u32 generation = 0;
    ScriptModuleHandle moduleHandle{};

    [[nodiscard]] constexpr bool isValid() const noexcept { return generation != 0 && moduleHandle.isValid(); }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return isValid(); }

    friend constexpr bool operator==(const HostScriptHandle&, const HostScriptHandle&) noexcept = default;
};

/// Multi-runtime orchestrator bound to a TypeRegistry.
///
/// Threading & re-entrancy: IScriptRuntime methods are always invoked WITHOUT holding the host's internal
/// slot lock, so a script may call back into the host (tick -> setLimits, invokeExport -> loadScript, a C++
/// method that triggers TypeRegistry::unregisterModule, ...) without deadlocking. Configuration operations
/// (initialize, shutdown, register/unregisterRuntime, setLimits, setDebugHook, breakpoints) are serialized by a
/// recursive mutex. Runtimes are kept alive by shared ownership while a call is in flight; a runtime must still
/// tolerate shutdown() racing with tick()/invokeExport() issued from another thread.
class CYSIGYR_VISIBLE_CLASS ScriptHost final : public IModuleLifecycleListener {
public:
    ScriptHost() = default;
    CYSIGYR_SCRIPT_API ~ScriptHost() override;

    CY_NON_COPYABLE_NON_MOVABLE(ScriptHost);

    /// Initializes the host against `registry` and subscribes to Hot-Reload module lifecycle events.
    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Status initialize(TypeRegistry& registry);

    /// Shuts down all registered runtimes in reverse order and detaches from `TypeRegistry`.
    CYSIGYR_SCRIPT_API void shutdown() noexcept;

    [[nodiscard]] CYSIGYR_SCRIPT_API bool isInitialized() const noexcept;

    /// Registers an external scripting runtime plugin (e.g. Luau, C#, AngelScript, WASM, Nodal).
    /// If the host is already initialized, `runtime->initialize(*registry_)` is called immediately.
    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Status registerRuntime(std::unique_ptr<IScriptRuntime> runtime);

    /// Shuts down and removes a runtime by canonical name.
    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Status unregisterRuntime(std::string_view runtimeName);

    /// Raw pointer: valid until the runtime is unregistered or the host is shut down.
    [[nodiscard]] CYSIGYR_SCRIPT_API IScriptRuntime* findRuntime(std::string_view runtimeName) const noexcept;
    [[nodiscard]] CYSIGYR_SCRIPT_API IScriptRuntime* findRuntimeForPath(std::string_view virtualPath) const noexcept;
    /// Copies of the registered runtime names (stay valid after unregisterRuntime).
    [[nodiscard]] CYSIGYR_SCRIPT_API std::vector<std::string> runtimeNames() const;
    [[nodiscard]] CYSIGYR_SCRIPT_API usize runtimeCount() const noexcept;

    /// Loads a script using an explicitly named runtime.
    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Result<HostScriptHandle> loadScript(std::string_view runtimeName,
                                                                                 const ScriptLoadRequest& request);

    /// Loads a script by matching `request.virtualPath` extension against registered runtimes.
    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Result<HostScriptHandle> loadScriptAuto(const ScriptLoadRequest& request);

    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Status hotReloadScript(HostScriptHandle handle,
                                                                    const ScriptLoadRequest& request);
    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Status unloadScript(HostScriptHandle handle);

    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Result<Variant> invokeExport(HostScriptHandle handle,
                                                                          std::string_view exportName,
                                                                          cysokl::Span<const Variant> args = {});

    CYSIGYR_SCRIPT_API void tick(f32 deltaSeconds);

    /// Limits of the default context (kDefaultScriptContext): exactly setContextLimits(kDefaultScriptContext, limits).
    CYSIGYR_SCRIPT_API void setLimits(const ScriptLimits& limits) noexcept;

    /// Limits of an execution context, forwarded to every runtime now and to runtimes registered later. Exports
    /// and callables of a module run under the limits of the module's context (ScriptLoadRequest::context).
    CYSIGYR_SCRIPT_API void setContextLimits(ScriptContextId context, const ScriptLimits& limits);
    /// `context` falls back to the default context's limits. For kDefaultScriptContext: back to
    /// ScriptLimits::sandboxed().
    CYSIGYR_SCRIPT_API void clearContextLimits(ScriptContextId context) noexcept;
    /// Effective limits of `context` (its own, else the default context's).
    [[nodiscard]] CYSIGYR_SCRIPT_API ScriptLimits contextLimits(ScriptContextId context) const;
    [[nodiscard]] CYSIGYR_SCRIPT_API bool hasContextLimits(ScriptContextId context) const;

    CYSIGYR_SCRIPT_API void setDebugHook(IScriptDebugHook* hook) noexcept;
    CYSIGYR_SCRIPT_API void addBreakpoint(const ScriptBreakpoint& bp);
    CYSIGYR_SCRIPT_API void clearBreakpoints() noexcept;

    /// Asynchronous debugging: routes to the runtime handling `virtualPath`'s extension (NotFound when none).
    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Result<std::vector<ScriptBreakpointStatus>> setSourceBreakpoints(
        std::string_view virtualPath, cysokl::Span<const ScriptBreakpoint> breakpoints);
    /// Forwarded to every runtime with AsyncDebugging, now and on later registration.
    CYSIGYR_SCRIPT_API void setExceptionBreakMode(ScriptExceptionBreakMode mode);

    /// IModuleLifecycleListener: forwards Hot-Reload module teardown to all runtimes.
    CYSIGYR_SCRIPT_API void onModuleUnregistered(ModuleId moduleId) noexcept override;

    [[nodiscard]] CYSIGYR_SCRIPT_API ScriptRuntimeStats aggregatedStats() const noexcept;

private:
    using RuntimePtr = std::shared_ptr<IScriptRuntime>;

    struct RuntimeSlot {
        RuntimePtr runtime;
        u32 generation = 1; ///< Never reset (slots are kept after shutdown) so stale handles stay invalid.
        bool initialized = false;
        /// CyInsightLib sites of this runtime's exports and ticks (CYSIGYR_TRACE; null otherwise). Present in every
        /// build so the layout never depends on tracing.
        const void* invokeTraceSite = nullptr;
        const void* tickTraceSite = nullptr;
    };
    struct RuntimeRef {
        RuntimePtr runtime;
        const void* traceSite = nullptr;
    };

    const RuntimeSlot* findSlotByNameLocked(std::string_view name) const noexcept;
    const RuntimeSlot* findSlotByPathLocked(std::string_view virtualPath) const noexcept;
    const RuntimeSlot* findSlotByHandleLocked(HostScriptHandle handle) const noexcept;
    RuntimePtr runtimeForHandle(HostScriptHandle handle) const noexcept;
    RuntimeRef invokeTargetForHandle(HostScriptHandle handle) const noexcept;
    std::vector<RuntimePtr> snapshotRuntimes(bool initializedOnly) const;
    std::vector<RuntimeRef> snapshotTickTargets() const;
    static void bumpGeneration(RuntimeSlot& slot) noexcept;

    // Lock order: configMutex_ -> mutex_. Runtime methods are never called while holding mutex_.
    mutable std::recursive_mutex configMutex_; ///< Serializes configuration ops; guards limits_/contextLimits_/debugHook_/breakpoints_.
    mutable std::shared_mutex mutex_;          ///< Guards slots_ and registry_.
    TypeRegistry* registry_ = nullptr;
    struct ContextLimits {
        ScriptContextId context = kDefaultScriptContext;
        ScriptLimits limits{};
    };

    static cysokl::Status checkContext(const IScriptRuntime& runtime, const ScriptLoadRequest& request) noexcept;
    void configureRuntime(IScriptRuntime& runtime) const;

    ScriptLimits limits_ = ScriptLimits::sandboxed(); ///< Default context.
    std::vector<ContextLimits> contextLimits_;        ///< Other contexts with limits of their own.
    IScriptDebugHook* debugHook_ = nullptr;
    std::vector<ScriptBreakpoint> breakpoints_;
    ScriptExceptionBreakMode exceptionBreakMode_ = ScriptExceptionBreakMode::Never;
    std::vector<RuntimeSlot> slots_;
};

} // namespace cysigyr
