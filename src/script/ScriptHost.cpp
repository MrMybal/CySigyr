// CySigyr - ScriptHost.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/script/ScriptHost.h"

#include "../core/Trace.h"

#include <mutex>

namespace cysigyr {

namespace {

CYSIGYR_TRACE_VALUE_DEFINE(kTraceRuntimeCount, "CySigyr/Script/Runtimes", "runtimes", UInt64);

#if CYSIGYR_DETAIL_TRACE_ON
template <class Slots>
[[nodiscard]] usize countRuntimes(const Slots& slots) noexcept {
    usize count = 0;
    for (const auto& slot : slots) {
        count += slot.runtime != nullptr ? 1u : 0u;
    }
    return count;
}

/// "CySigyr/Script/<runtime>/<operation>": one site per runtime, created when it registers (MakeSite locks).
[[nodiscard]] const void* makeRuntimeSite(std::string_view runtimeName, std::string_view operation) {
    std::string name("CySigyr/Script/");
    name.append(runtimeName);
    name += '/';
    name.append(operation);
    return CYSIGYR_TRACE_MAKE_SITE(name);
}
#endif

[[nodiscard]] bool hasExtensionInsensitive(std::string_view path, std::string_view ext) noexcept {
    if (ext.empty() || path.size() < ext.size()) {
        return false;
    }
    const std::string_view tail = path.substr(path.size() - ext.size());
    for (usize i = 0; i < ext.size(); ++i) {
        char a = tail[i];
        char b = ext[i];
        if (a >= 'A' && a <= 'Z') {
            a = static_cast<char>(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = static_cast<char>(b - 'A' + 'a');
        }
        if (a != b) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool hasCapability(const IScriptRuntime& runtime, ScriptRuntimeCapabilities cap) noexcept {
    return cysokl::hasAny(runtime.capabilities(), cap);
}

} // namespace

cysokl::Status ScriptHost::checkContext(const IScriptRuntime& runtime, const ScriptLoadRequest& request) noexcept {
    // A runtime that does not enforce contexts would run the script under the default context's limits: refuse
    // rather than silently grant a sandboxed mod the gameplay budget.
    if (request.context != kDefaultScriptContext && !hasCapability(runtime, ScriptRuntimeCapabilities::ExecutionContexts)) {
        return cysokl::Status(cysokl::ErrorCode::NotSupported,
                              "Script runtime does not support execution contexts other than the default one");
    }
    return cysokl::Status::success();
}

void ScriptHost::configureRuntime(IScriptRuntime& runtime) const {
    runtime.setLimits(limits_);
    for (const ContextLimits& entry : contextLimits_) {
        runtime.setContextLimits(entry.context, entry.limits);
    }
    runtime.setDebugHook(debugHook_);
    for (const ScriptBreakpoint& bp : breakpoints_) {
        runtime.addBreakpoint(bp);
    }
    if (exceptionBreakMode_ != ScriptExceptionBreakMode::Never &&
        hasCapability(runtime, ScriptRuntimeCapabilities::AsyncDebugging)) {
        runtime.setExceptionBreakMode(exceptionBreakMode_).ignore();
    }
}

ScriptHost::~ScriptHost() { shutdown(); }

void ScriptHost::bumpGeneration(RuntimeSlot& slot) noexcept {
    ++slot.generation;
    if (slot.generation == 0) {
        slot.generation = 1;
    }
}

bool ScriptHost::isInitialized() const noexcept {
    std::shared_lock lock(mutex_);
    return registry_ != nullptr;
}

cysokl::Status ScriptHost::initialize(TypeRegistry& registry) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/Initialize");
    std::lock_guard config(configMutex_);
    std::vector<std::pair<usize, RuntimePtr>> pending;
    {
        std::unique_lock lock(mutex_);
        if (registry_ != nullptr) {
            return cysokl::Status(cysokl::ErrorCode::InvalidState, "ScriptHost is already initialized");
        }
        registry_ = &registry;
        for (usize i = 0; i < slots_.size(); ++i) {
            if (slots_[i].runtime != nullptr && !slots_[i].initialized) {
                pending.emplace_back(i, slots_[i].runtime);
            }
        }
    }
    registry.addModuleListener(this);

    // Runtimes were configured (limits/hook/breakpoints) when registered and on every later change.
    usize done = 0;
    for (; done < pending.size(); ++done) {
        const cysokl::Status st = pending[done].second->initialize(registry);
        if (st.failed()) {
            // Roll back to the uninitialized state: no half-initialized host.
            registry.removeModuleListener(this);
            for (usize j = 0; j < done; ++j) {
                pending[j].second->shutdown();
            }
            std::unique_lock lock(mutex_);
            registry_ = nullptr;
            return st;
        }
    }

    std::unique_lock lock(mutex_);
    for (const auto& [index, runtime] : pending) {
        if (slots_[index].runtime == runtime) {
            slots_[index].initialized = true;
        }
    }
    return cysokl::Status::success();
}

void ScriptHost::shutdown() noexcept {
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/Shutdown");
    std::lock_guard config(configMutex_);
    std::vector<std::pair<RuntimePtr, bool>> doomed;
    TypeRegistry* regToDetach = nullptr;
    {
        std::unique_lock lock(mutex_);
        for (RuntimeSlot& slot : slots_) {
            if (slot.runtime != nullptr) {
                doomed.emplace_back(std::move(slot.runtime), slot.initialized);
                slot.runtime.reset();
                slot.initialized = false;
                bumpGeneration(slot); // slots are kept: generations keep invalidating pre-shutdown handles
            }
        }
        CYSIGYR_TRACE_VALUE_SET(kTraceRuntimeCount, u64{0});
        regToDetach = registry_;
        registry_ = nullptr;
    }
    if (regToDetach != nullptr) {
        regToDetach->removeModuleListener(this);
    }
    for (auto it = doomed.rbegin(); it != doomed.rend(); ++it) {
        if (it->second) {
            it->first->shutdown();
        }
    }
    // `doomed` releases the runtimes here (or later, when the last in-flight call returns).
}

cysokl::Status ScriptHost::registerRuntime(std::unique_ptr<IScriptRuntime> runtime) {
    if (runtime == nullptr || runtime->runtimeName().empty()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "IScriptRuntime must be non-null with a non-empty name");
    }
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/RegisterRuntime");
    std::lock_guard config(configMutex_);
    TypeRegistry* registry = nullptr;
    {
        std::shared_lock lock(mutex_);
        if (findSlotByNameLocked(runtime->runtimeName()) != nullptr) {
            return cysokl::Status(cysokl::ErrorCode::AlreadyExists, "Script runtime with this name is already registered");
        }
        registry = registry_;
    }

    RuntimePtr shared(std::move(runtime));
    configureRuntime(*shared);
    bool initialized = false;
    if (registry != nullptr) {
        const cysokl::Status st = shared->initialize(*registry);
        if (st.failed()) {
            return st;
        }
        initialized = true;
    }
#if CYSIGYR_DETAIL_TRACE_ON
    // Same runtime name, same sites: a runtime registered again (hot reload of its plugin) keeps its trace rows.
    const void* invokeSite = makeRuntimeSite(shared->runtimeName(), "InvokeExport");
    const void* tickSite = makeRuntimeSite(shared->runtimeName(), "Tick");
#else
    const void* invokeSite = nullptr;
    const void* tickSite = nullptr;
#endif

    std::unique_lock lock(mutex_);
    // Reuse an empty slot if available, bumping generation so old handles remain invalid.
    for (RuntimeSlot& slot : slots_) {
        if (slot.runtime == nullptr) {
            slot.runtime = std::move(shared);
            slot.initialized = initialized;
            slot.invokeTraceSite = invokeSite;
            slot.tickTraceSite = tickSite;
            bumpGeneration(slot);
            CYSIGYR_TRACE_VALUE_SET(kTraceRuntimeCount, static_cast<u64>(countRuntimes(slots_)));
            return cysokl::Status::success();
        }
    }
    slots_.push_back(RuntimeSlot{std::move(shared), 1u, initialized, invokeSite, tickSite});
    CYSIGYR_TRACE_VALUE_SET(kTraceRuntimeCount, static_cast<u64>(countRuntimes(slots_)));
    return cysokl::Status::success();
}

cysokl::Status ScriptHost::unregisterRuntime(std::string_view runtimeName) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/UnregisterRuntime");
    std::lock_guard config(configMutex_);
    RuntimePtr doomed;
    bool wasInitialized = false;
    {
        std::unique_lock lock(mutex_);
        RuntimeSlot* slot = const_cast<RuntimeSlot*>(findSlotByNameLocked(runtimeName));
        if (slot == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Script runtime not found");
        }
        doomed = std::move(slot->runtime);
        slot->runtime.reset();
        wasInitialized = slot->initialized;
        slot->initialized = false;
        bumpGeneration(*slot);
        CYSIGYR_TRACE_VALUE_SET(kTraceRuntimeCount, static_cast<u64>(countRuntimes(slots_)));
    }
    if (wasInitialized) {
        doomed->shutdown();
    }
    return cysokl::Status::success();
}

const ScriptHost::RuntimeSlot* ScriptHost::findSlotByNameLocked(std::string_view name) const noexcept {
    for (const RuntimeSlot& slot : slots_) {
        if (slot.runtime != nullptr && slot.runtime->runtimeName() == name) {
            return &slot;
        }
    }
    return nullptr;
}

const ScriptHost::RuntimeSlot* ScriptHost::findSlotByPathLocked(std::string_view virtualPath) const noexcept {
    for (const RuntimeSlot& slot : slots_) {
        if (slot.runtime != nullptr && hasExtensionInsensitive(virtualPath, slot.runtime->fileExtension())) {
            return &slot;
        }
    }
    return nullptr;
}

const ScriptHost::RuntimeSlot* ScriptHost::findSlotByHandleLocked(HostScriptHandle handle) const noexcept {
    if (!handle.isValid() || handle.runtimeIndex >= slots_.size()) {
        return nullptr;
    }
    const RuntimeSlot& slot = slots_[handle.runtimeIndex];
    if (slot.runtime == nullptr || !slot.initialized || slot.generation != handle.generation) {
        return nullptr;
    }
    return &slot;
}

ScriptHost::RuntimePtr ScriptHost::runtimeForHandle(HostScriptHandle handle) const noexcept {
    std::shared_lock lock(mutex_);
    const RuntimeSlot* slot = findSlotByHandleLocked(handle);
    return slot != nullptr ? slot->runtime : nullptr;
}

ScriptHost::RuntimeRef ScriptHost::invokeTargetForHandle(HostScriptHandle handle) const noexcept {
    std::shared_lock lock(mutex_);
    const RuntimeSlot* slot = findSlotByHandleLocked(handle);
    return slot != nullptr ? RuntimeRef{slot->runtime, slot->invokeTraceSite} : RuntimeRef{};
}

std::vector<ScriptHost::RuntimeRef> ScriptHost::snapshotTickTargets() const {
    std::vector<RuntimeRef> out;
    std::shared_lock lock(mutex_);
    out.reserve(slots_.size());
    for (const RuntimeSlot& slot : slots_) {
        if (slot.runtime != nullptr && slot.initialized) {
            out.push_back(RuntimeRef{slot.runtime, slot.tickTraceSite});
        }
    }
    return out;
}

std::vector<ScriptHost::RuntimePtr> ScriptHost::snapshotRuntimes(bool initializedOnly) const {
    std::vector<RuntimePtr> out;
    std::shared_lock lock(mutex_);
    out.reserve(slots_.size());
    for (const RuntimeSlot& slot : slots_) {
        if (slot.runtime != nullptr && (!initializedOnly || slot.initialized)) {
            out.push_back(slot.runtime);
        }
    }
    return out;
}

IScriptRuntime* ScriptHost::findRuntime(std::string_view runtimeName) const noexcept {
    std::shared_lock lock(mutex_);
    const RuntimeSlot* slot = findSlotByNameLocked(runtimeName);
    return slot != nullptr ? slot->runtime.get() : nullptr;
}

IScriptRuntime* ScriptHost::findRuntimeForPath(std::string_view virtualPath) const noexcept {
    std::shared_lock lock(mutex_);
    const RuntimeSlot* slot = findSlotByPathLocked(virtualPath);
    return slot != nullptr ? slot->runtime.get() : nullptr;
}

std::vector<std::string> ScriptHost::runtimeNames() const {
    std::shared_lock lock(mutex_);
    std::vector<std::string> names;
    for (const RuntimeSlot& slot : slots_) {
        if (slot.runtime != nullptr) {
            names.emplace_back(slot.runtime->runtimeName());
        }
    }
    return names;
}

usize ScriptHost::runtimeCount() const noexcept {
    std::shared_lock lock(mutex_);
    usize count = 0;
    for (const RuntimeSlot& slot : slots_) {
        if (slot.runtime != nullptr) {
            ++count;
        }
    }
    return count;
}

cysokl::Result<HostScriptHandle> ScriptHost::loadScript(std::string_view runtimeName,
                                                        const ScriptLoadRequest& request) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/LoadScript");
    RuntimePtr runtime;
    u32 index = 0;
    u32 generation = 0;
    {
        std::shared_lock lock(mutex_);
        if (registry_ == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::InvalidState, "ScriptHost is not initialized");
        }
        const RuntimeSlot* slot = findSlotByNameLocked(runtimeName);
        if (slot == nullptr || !slot->initialized) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Requested script runtime not registered");
        }
        runtime = slot->runtime;
        index = static_cast<u32>(slot - slots_.data());
        generation = slot->generation;
    }
    CY_TRY(checkContext(*runtime, request));
    auto res = runtime->loadScript(request);
    if (res.failed()) {
        return res.status();
    }
    return HostScriptHandle{index, generation, res.value()};
}

cysokl::Result<HostScriptHandle> ScriptHost::loadScriptAuto(const ScriptLoadRequest& request) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/LoadScript");
    RuntimePtr runtime;
    u32 index = 0;
    u32 generation = 0;
    {
        std::shared_lock lock(mutex_);
        if (registry_ == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::InvalidState, "ScriptHost is not initialized");
        }
        for (usize i = 0; i < slots_.size(); ++i) {
            const RuntimeSlot& slot = slots_[i];
            if (slot.runtime != nullptr && slot.initialized &&
                hasExtensionInsensitive(request.virtualPath, slot.runtime->fileExtension())) {
                runtime = slot.runtime;
                index = static_cast<u32>(i);
                generation = slot.generation;
                break;
            }
        }
        if (runtime == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "No registered script runtime matches script file extension");
        }
    }
    CY_TRY(checkContext(*runtime, request));
    auto res = runtime->loadScript(request);
    if (res.failed()) {
        return res.status();
    }
    return HostScriptHandle{index, generation, res.value()};
}

cysokl::Status ScriptHost::hotReloadScript(HostScriptHandle handle, const ScriptLoadRequest& request) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/HotReloadScript");
    const RuntimePtr runtime = runtimeForHandle(handle);
    if (runtime == nullptr) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Invalid or stale HostScriptHandle");
    }
    CY_TRY(checkContext(*runtime, request));
    return runtime->hotReloadScript(handle.moduleHandle, request);
}

cysokl::Status ScriptHost::unloadScript(HostScriptHandle handle) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/UnloadScript");
    const RuntimePtr runtime = runtimeForHandle(handle);
    if (runtime == nullptr) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Invalid or stale HostScriptHandle");
    }
    return runtime->unloadScript(handle.moduleHandle);
}

cysokl::Result<Variant> ScriptHost::invokeExport(HostScriptHandle handle, std::string_view exportName,
                                                 cysokl::Span<const Variant> args) {
    const RuntimeRef target = invokeTargetForHandle(handle);
    if (target.runtime == nullptr) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Invalid or stale HostScriptHandle");
    }
    CYSIGYR_TRACE_DYNAMIC_SCOPE(target.traceSite); // "CySigyr/Script/<runtime>/InvokeExport"
    return target.runtime->invokeExport(handle.moduleHandle, exportName, args);
}

void ScriptHost::tick(f32 deltaSeconds) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/Tick");
    for (const RuntimeRef& target : snapshotTickTargets()) {
        CYSIGYR_TRACE_DYNAMIC_SCOPE(target.traceSite); // "CySigyr/Script/<runtime>/Tick"
        target.runtime->tick(deltaSeconds);
    }
}

void ScriptHost::setLimits(const ScriptLimits& limits) noexcept {
    std::lock_guard config(configMutex_);
    limits_ = limits;
    for (const RuntimePtr& runtime : snapshotRuntimes(false)) {
        runtime->setLimits(limits);
    }
}

void ScriptHost::setContextLimits(ScriptContextId context, const ScriptLimits& limits) {
    if (context == kDefaultScriptContext) {
        setLimits(limits);
        return;
    }
    std::lock_guard config(configMutex_);
    bool found = false;
    for (ContextLimits& entry : contextLimits_) {
        if (entry.context == context) {
            entry.limits = limits;
            found = true;
            break;
        }
    }
    if (!found) {
        contextLimits_.push_back(ContextLimits{context, limits});
    }
    for (const RuntimePtr& runtime : snapshotRuntimes(false)) {
        runtime->setContextLimits(context, limits);
    }
}

void ScriptHost::clearContextLimits(ScriptContextId context) noexcept {
    if (context == kDefaultScriptContext) {
        setLimits(ScriptLimits::sandboxed());
        return;
    }
    std::lock_guard config(configMutex_);
    bool found = false;
    for (usize i = 0; i < contextLimits_.size(); ++i) {
        if (contextLimits_[i].context == context) {
            contextLimits_.erase(contextLimits_.begin() + static_cast<std::ptrdiff_t>(i));
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }
    std::vector<RuntimePtr> runtimes;
    try {
        runtimes = snapshotRuntimes(false);
    } catch (...) {
        return; // out of memory: the runtimes keep the old limits, which are never more permissive than intended
    }
    for (const RuntimePtr& runtime : runtimes) {
        runtime->clearContextLimits(context);
    }
}

ScriptLimits ScriptHost::contextLimits(ScriptContextId context) const {
    std::lock_guard config(configMutex_);
    for (const ContextLimits& entry : contextLimits_) {
        if (entry.context == context) {
            return entry.limits;
        }
    }
    return limits_;
}

bool ScriptHost::hasContextLimits(ScriptContextId context) const {
    std::lock_guard config(configMutex_);
    if (context == kDefaultScriptContext) {
        return true;
    }
    for (const ContextLimits& entry : contextLimits_) {
        if (entry.context == context) {
            return true;
        }
    }
    return false;
}

void ScriptHost::setDebugHook(IScriptDebugHook* hook) noexcept {
    std::lock_guard config(configMutex_);
    debugHook_ = hook;
    for (const RuntimePtr& runtime : snapshotRuntimes(false)) {
        runtime->setDebugHook(hook);
    }
}

void ScriptHost::addBreakpoint(const ScriptBreakpoint& bp) {
    std::lock_guard config(configMutex_);
    breakpoints_.push_back(bp);
    for (const RuntimePtr& runtime : snapshotRuntimes(false)) {
        runtime->addBreakpoint(bp);
    }
}

void ScriptHost::clearBreakpoints() noexcept {
    std::lock_guard config(configMutex_);
    breakpoints_.clear();
    for (const RuntimePtr& runtime : snapshotRuntimes(false)) {
        runtime->clearBreakpoints();
    }
}

cysokl::Result<std::vector<ScriptBreakpointStatus>> ScriptHost::setSourceBreakpoints(
    std::string_view virtualPath, cysokl::Span<const ScriptBreakpoint> breakpoints) {
    RuntimePtr runtime;
    {
        std::shared_lock lock(mutex_);
        const RuntimeSlot* slot = findSlotByPathLocked(virtualPath);
        if (slot == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "No registered script runtime matches script file extension");
        }
        runtime = slot->runtime;
    }
    return runtime->setSourceBreakpoints(virtualPath, breakpoints);
}

void ScriptHost::setExceptionBreakMode(ScriptExceptionBreakMode mode) {
    std::lock_guard config(configMutex_);
    exceptionBreakMode_ = mode;
    for (const RuntimePtr& runtime : snapshotRuntimes(false)) {
        if (hasCapability(*runtime, ScriptRuntimeCapabilities::AsyncDebugging)) {
            runtime->setExceptionBreakMode(mode).ignore();
        }
    }
}

void ScriptHost::onModuleUnregistered(ModuleId moduleId) noexcept {
    CYSIGYR_TRACE_SCOPE("CySigyr/Script/ModuleUnregistered");
    // No host lock held while forwarding: a runtime may re-enter the host or the registry safely.
    for (const RuntimePtr& runtime : snapshotRuntimes(true)) {
        runtime->onModuleUnregistered(moduleId);
    }
}

ScriptRuntimeStats ScriptHost::aggregatedStats() const noexcept {
    ScriptRuntimeStats total{};
    for (const RuntimePtr& runtime : snapshotRuntimes(false)) {
        const ScriptRuntimeStats s = runtime->stats();
        total.loadedModules += s.loadedModules;
        total.allocatedMemoryBytes += s.allocatedMemoryBytes;
        total.totalInvocations += s.totalInvocations;
        total.totalInstructionsExecuted += s.totalInstructionsExecuted;
        total.limitViolations += s.limitViolations;
    }
    return total;
}

} // namespace cysigyr
