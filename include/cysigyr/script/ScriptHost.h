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
/// Threading & re-entrancy: IScriptRuntime methods are invoked WITHOUT holding the locks that guard the slots and
/// the settings, so a script may call back into the host (tick -> setLimits, invokeExport -> loadScript, a C++
/// method that triggers TypeRegistry::unregisterModule, ...) while other threads configure it, without
/// deadlocking. A setting (limits, context limits, debug hook, exception mode) reached every runtime when its
/// setter returns; when several threads change the same setting at once, a runtime may see an older value again for
/// a moment, and every runtime ends with the value the host keeps.
/// Breakpoints reach each runtime in order, from one thread at a time: a call made while another thread is
/// delivering leaves its breakpoint to that thread.
/// Only the lifecycle operations (initialize, shutdown, registerRuntime, unregisterRuntime) are serialized, by a
/// recursive mutex of their own, held while a runtime initializes or shuts down: a script must not call them
/// while another thread may be in one. Runtimes are kept alive by shared ownership while a call is in flight; a
/// runtime must tolerate configuration calls from any thread from its registration on, and shutdown() racing with
/// tick(), invokeExport() or a configuration call issued from another thread.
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

    /// The previous hook must outlive this call, and any other setDebugHook or registerRuntime running meanwhile in
    /// another thread: such a call may hand it to a runtime once more before giving it the new one.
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

    /// How far a runtime is in the host's breakpoint list. Guarded by configMutex_.
    struct BreakpointDelivery {
        u64 epoch = 0;           ///< breakpointsEpoch_ the runtime has (another value: it must clear first).
        usize count = 0;         ///< Breakpoints of that epoch given to the runtime.
        bool delivering = false; ///< A thread is giving it the rest.
    };

    struct RuntimeSlot {
        RuntimePtr runtime;
        u32 generation = 1; ///< Never reset (slots are kept after shutdown) so stale handles stay invalid.
        bool initialized = false;
        /// CyInsightLib sites of this runtime's exports and ticks (CYSIGYR_TRACE; null otherwise). Present in every
        /// build so the layout never depends on tracing.
        const void* invokeTraceSite = nullptr;
        const void* tickTraceSite = nullptr;
        std::shared_ptr<BreakpointDelivery> breakpoints;
    };
    struct RuntimeRef {
        RuntimePtr runtime;
        const void* traceSite = nullptr;
    };
    /// A runtime the settings go to: registered, or being registered.
    struct ConfigTarget {
        RuntimePtr runtime;
        std::shared_ptr<BreakpointDelivery> breakpoints;
    };

    const RuntimeSlot* findSlotByNameLocked(std::string_view name) const noexcept;
    const RuntimeSlot* findSlotByPathLocked(std::string_view virtualPath) const noexcept;
    const RuntimeSlot* findSlotByHandleLocked(HostScriptHandle handle) const noexcept;
    RuntimePtr runtimeForHandle(HostScriptHandle handle) const noexcept;
    RuntimeRef invokeTargetForHandle(HostScriptHandle handle) const noexcept;
    std::vector<RuntimePtr> snapshotRuntimes(bool initializedOnly) const;
    std::vector<RuntimeRef> snapshotTickTargets() const;
    std::vector<ConfigTarget> snapshotConfigTargets() const;
    static void bumpGeneration(RuntimeSlot& slot) noexcept;

    // Lock order: lifecycleMutex_ -> configMutex_ or mutex_ (never both of these). Only lifecycleMutex_ is ever
    // held while a runtime is called, and only for IScriptRuntime::initialize / shutdown and the settings of a
    // runtime being registered.
    mutable std::recursive_mutex lifecycleMutex_; ///< Serializes initialize, shutdown and (un)registerRuntime.
    mutable std::mutex configMutex_;              ///< Guards the settings below, for a few reads / writes only.
    mutable std::shared_mutex mutex_;             ///< Guards slots_, registering_ and registry_.
    TypeRegistry* registry_ = nullptr;
    struct ContextLimits {
        ScriptContextId context = kDefaultScriptContext;
        ScriptLimits limits{};
        u64 version = 0;
    };

    static cysokl::Status checkContext(const IScriptRuntime& runtime, const ScriptLoadRequest& request) noexcept;

    // Each of these brings one runtime to the host's current value, whatever other threads do meanwhile: the value
    // is read under configMutex_, sent without it, then read again until the one sent is the current one.
    void configureRuntime(const ConfigTarget& target) const;
    void syncLimits(IScriptRuntime& runtime) const noexcept;
    void syncContextLimits(IScriptRuntime& runtime, ScriptContextId context) const;
    void syncDebugHook(IScriptRuntime& runtime) const noexcept;
    void syncExceptionBreakMode(IScriptRuntime& runtime) const;
    void deliverBreakpoints(const ConfigTarget& target) const;

    // A version is the value of settingVersion_ when the setting changed: never reused, never 0.
    u64 settingVersion_ = 1;
    ScriptLimits limits_ = ScriptLimits::sandboxed(); ///< Default context.
    u64 limitsVersion_ = 1;
    std::vector<ContextLimits> contextLimits_;        ///< Other contexts with limits of their own.
    IScriptDebugHook* debugHook_ = nullptr;
    u64 debugHookVersion_ = 1;
    std::vector<ScriptBreakpoint> breakpoints_;
    u64 breakpointsEpoch_ = 1;                        ///< Changes when the list is cleared.
    ScriptExceptionBreakMode exceptionBreakMode_ = ScriptExceptionBreakMode::Never;
    u64 exceptionBreakModeVersion_ = 1;
    std::vector<RuntimeSlot> slots_;
    std::vector<ConfigTarget> registering_; ///< Being configured and initialized by registerRuntime.
};

} // namespace cysigyr
