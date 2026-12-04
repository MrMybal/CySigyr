// CySigyr - ScriptContractRegression.cpp
// Jalon 3 validation:
//   - Multi-runtime ScriptHost with 2 simultaneous mock runtimes ("mock-text" + "mock-nodal")
//   - Both runtimes invoke real C++ reflected methods, read/write fields & emit/connect signals via TypeRegistry
//   - Extension auto-routing, hotReloadScript, tick(dt), ScriptLimits quota enforcement
//   - IScriptDebugHook (line breakpoint + nodal nodeId breakpoint + onLimitExceeded)
//   - Hot-Reload ModuleId unregistration -> ScriptHost::onModuleUnregistered -> both runtimes purge caches!
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"

#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace cysigyr;

namespace {

struct CombatActor {
    f32 hp = 100.0f;
    i32 combo = 0;
    Signal<f32> onHit;

    f32 applyHit(f32 dmg) {
        hp -= dmg;
        ++combo;
        onHit.emit(dmg);
        return hp;
    }
};

struct RecordingDebugHook final : IScriptDebugHook {
    std::vector<ScriptStackFrame> hitFrames;
    std::vector<std::string> hitRuntimes;
    std::vector<std::string> limitReasons;
    std::vector<ScriptDiagnostic> diagnostics;
    ScriptDebugAction nextAction = ScriptDebugAction::Continue;

    ScriptDebugAction onBreakpoint(std::string_view runtimeName, const ScriptStackFrame& topFrame,
                                   cysokl::Span<const ScriptStackFrame>) noexcept override {
        hitRuntimes.emplace_back(runtimeName);
        hitFrames.push_back(topFrame);
        return nextAction;
    }

    void onDiagnostic(const ScriptDiagnostic& diagnostic) noexcept override { diagnostics.push_back(diagnostic); }

    void onLimitExceeded(std::string_view runtimeName, std::string_view reason) noexcept override {
        limitReasons.push_back(std::string(runtimeName) + ":" + std::string(reason));
    }
};

// Mock Runtime #1: simulates an external text scripting plugin (e.g. future Luau / C# plugin).
class MockTextRuntime final : public IScriptRuntime {
public:
    struct LoadedScript {
        std::string path;
        std::string source;
        ModuleId ownerModule{};
        const TypeMeta* cachedType = nullptr;
        u32 reloadCount = 0;
    };

    std::string_view runtimeName() const noexcept override { return "mock-text"; }
    std::string_view fileExtension() const noexcept override { return ".mscript"; }

    ScriptRuntimeCapabilities capabilities() const noexcept override {
        return ScriptRuntimeCapabilities::HotReload | ScriptRuntimeCapabilities::Breakpoints |
               ScriptRuntimeCapabilities::InstructionQuotas;
    }

    cysokl::Status initialize(TypeRegistry& registry) override {
        registry_ = &registry;
        return cysokl::Status::success();
    }

    void shutdown() noexcept override {
        scripts_.clear();
        registry_ = nullptr;
    }

    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest& request) override {
        if (request.virtualPath.empty()) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Empty script path");
        }
        const ScriptModuleHandle h(nextHandle_++);
        LoadedScript ls{};
        ls.path = std::string(request.virtualPath);
        ls.source = std::string(cysokl::toStringView(request.payload));
        ls.ownerModule = request.ownerModule;
        ls.cachedType = registry_ != nullptr ? registry_->findType("game.CombatActor") : nullptr;
        scripts_.emplace(h.value(), std::move(ls));
        stats_.loadedModules = scripts_.size();
        return h;
    }

    cysokl::Status hotReloadScript(ScriptModuleHandle handle, const ScriptLoadRequest& request) override {
        auto it = scripts_.find(handle.value());
        if (it == scripts_.end()) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Script handle not found");
        }
        it->second.source = std::string(cysokl::toStringView(request.payload));
        ++it->second.reloadCount;
        return cysokl::Status::success();
    }

    cysokl::Status unloadScript(ScriptModuleHandle handle) override {
        const usize erased = scripts_.erase(handle.value());
        stats_.loadedModules = scripts_.size();
        return erased > 0 ? cysokl::Status::success()
                          : cysokl::Status(cysokl::ErrorCode::NotFound, "Script handle not found");
    }

    void tick(f32 deltaSeconds) override { accumulatedDt += deltaSeconds; }

    cysokl::Result<Variant> invokeExport(ScriptModuleHandle handle, std::string_view exportName,
                                         cysokl::Span<const Variant> args) override {
        auto it = scripts_.find(handle.value());
        if (it == scripts_.end()) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Script not loaded");
        }
        ++stats_.totalInvocations;

        // Check line breakpoints
        if (debugHook_ != nullptr) {
            for (const ScriptBreakpoint& bp : breakpoints_) {
                if (bp.enabled && bp.virtualPath == it->second.path && bp.line == 10) {
                    ScriptStackFrame frame;
                    frame.functionName = std::string(exportName);
                    frame.virtualPath = it->second.path;
                    frame.line = 10;
                    const ScriptDebugAction act =
                        debugHook_->onBreakpoint(runtimeName(), frame, cysokl::Span<const ScriptStackFrame>(&frame, 1));
                    if (act == ScriptDebugAction::Abort) {
                        return cysokl::Status(cysokl::ErrorCode::Cancelled, "Aborted by debugger");
                    }
                }
            }
        }

        // Simulate instruction budget check
        if (exportName == "infiniteLoop") {
            const u64 cost = 50000;
            stats_.totalInstructionsExecuted += cost;
            if (limits_.maxInstructions > 0 && cost > limits_.maxInstructions) {
                ++stats_.limitViolations;
                if (debugHook_ != nullptr) {
                    debugHook_->onLimitExceeded(runtimeName(), "maxInstructions exceeded");
                }
                return cysokl::Status(cysokl::ErrorCode::Timeout, "Script instruction quota exceeded");
            }
        }

        if (exportName == "dealDamage" && args.size() >= 1 && registry_ != nullptr) {
            // Source encodes damage multiplier ("x2" -> 2.0f, otherwise 1.0f) to verify hotReload!
            const f32 mult = it->second.source == "x2" ? 2.0f : 1.0f;
            const auto ptr = args[0].tryGet<TypedPtrValue>();
            if (!ptr) {
                return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Expected TypedPtr to CombatActor");
            }
            const f32 baseDmg = args.size() >= 2 ? static_cast<f32>(args[1].asF64().value_or(10.0)) : 10.0f;
            Variant callArgs[] = {Variant(baseDmg * mult)};
            return registry_->invoke(AnyMutView::fromRaw(ptr->ptr, ptr->typeId), "applyHit", callArgs);
        }

        return cysokl::Status(cysokl::ErrorCode::NotFound, "Unknown export");
    }

    void setLimits(const ScriptLimits& limits) noexcept override { limits_ = limits; }
    void setDebugHook(IScriptDebugHook* hook) noexcept override { debugHook_ = hook; }
    void addBreakpoint(const ScriptBreakpoint& bp) override { breakpoints_.push_back(bp); }
    void clearBreakpoints() noexcept override { breakpoints_.clear(); }

    void onModuleUnregistered(ModuleId moduleId) noexcept override {
        ++unregisteredNotifications;
        for (auto it = scripts_.begin(); it != scripts_.end();) {
            if (it->second.cachedType != nullptr && it->second.cachedType->moduleId == moduleId) {
                it->second.cachedType = nullptr;
            }
            if (it->second.ownerModule == moduleId) {
                it = scripts_.erase(it);
            } else {
                ++it;
            }
        }
        stats_.loadedModules = scripts_.size();
    }

    ScriptRuntimeStats stats() const noexcept override { return stats_; }

    f32 accumulatedDt = 0.0f;
    u32 unregisteredNotifications = 0;

private:
    TypeRegistry* registry_ = nullptr;
    ScriptLimits limits_{};
    IScriptDebugHook* debugHook_ = nullptr;
    std::vector<ScriptBreakpoint> breakpoints_;
    std::unordered_map<u64, LoadedScript> scripts_;
    u64 nextHandle_ = 1;
    ScriptRuntimeStats stats_{};
};

// Mock Runtime #2: simulates a visual / nodal graph runtime plugin running alongside MockTextRuntime.
class MockNodalRuntime final : public IScriptRuntime {
public:
    std::string_view runtimeName() const noexcept override { return "mock-nodal"; }
    std::string_view fileExtension() const noexcept override { return ".nodal"; }

    ScriptRuntimeCapabilities capabilities() const noexcept override {
        return ScriptRuntimeCapabilities::HotReload | ScriptRuntimeCapabilities::NodeDebugging;
    }

    cysokl::Status initialize(TypeRegistry& registry) override {
        registry_ = &registry;
        return cysokl::Status::success();
    }

    void shutdown() noexcept override {
        graphs_.clear();
        registry_ = nullptr;
    }

    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest& request) override {
        const ScriptModuleHandle h(nextHandle_++);
        graphs_.emplace(h.value(), std::pair{std::string(request.virtualPath), request.ownerModule});
        stats_.loadedModules = graphs_.size();
        return h;
    }

    cysokl::Status hotReloadScript(ScriptModuleHandle handle, const ScriptLoadRequest&) override {
        return graphs_.find(handle.value()) != graphs_.end()
                   ? cysokl::Status::success()
                   : cysokl::Status(cysokl::ErrorCode::NotFound, "Graph not found");
    }

    cysokl::Status unloadScript(ScriptModuleHandle handle) override {
        const usize n = graphs_.erase(handle.value());
        stats_.loadedModules = graphs_.size();
        return n > 0 ? cysokl::Status::success() : cysokl::Status(cysokl::ErrorCode::NotFound, "Graph not found");
    }

    void tick(f32 deltaSeconds) override { accumulatedDt += deltaSeconds; }

    cysokl::Result<Variant> invokeExport(ScriptModuleHandle handle, std::string_view exportName,
                                         cysokl::Span<const Variant> args) override {
        const auto it = graphs_.find(handle.value());
        if (it == graphs_.end()) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Graph not loaded");
        }
        ++stats_.totalInvocations;

        if (debugHook_ != nullptr) {
            for (const ScriptBreakpoint& bp : breakpoints_) {
                if (bp.enabled && bp.virtualPath == it->second.first && bp.nodeId == "Node_Heal") {
                    ScriptStackFrame frame;
                    frame.functionName = std::string(exportName);
                    frame.virtualPath = it->second.first;
                    frame.nodeId = "Node_Heal";
                    (void)debugHook_->onBreakpoint(runtimeName(), frame,
                                                   cysokl::Span<const ScriptStackFrame>(&frame, 1));
                }
            }
        }

        if (exportName == "healActor" && args.size() >= 2 && registry_ != nullptr) {
            const auto ptr = args[0].tryGet<TypedPtrValue>();
            if (!ptr) {
                return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Expected TypedPtr");
            }
            const AnyMutView view = AnyMutView::fromRaw(ptr->ptr, ptr->typeId);
            auto curHp = registry_->getField(view, "hp");
            if (curHp.failed()) {
                return curHp.status();
            }
            const f32 nextHp = curHp.value().tryGet<f32>().value_or(0.0f) + static_cast<f32>(args[1].asF64().value_or(0.0));
            const cysokl::Status st = registry_->setField(view, "hp", Variant(nextHp));
            if (st.failed()) {
                return st;
            }
            return Variant(nextHp);
        }

        return cysokl::Status(cysokl::ErrorCode::NotFound, "Unknown graph entry point");
    }

    void setLimits(const ScriptLimits& limits) noexcept override { limits_ = limits; }
    void setDebugHook(IScriptDebugHook* hook) noexcept override { debugHook_ = hook; }
    void addBreakpoint(const ScriptBreakpoint& bp) override { breakpoints_.push_back(bp); }
    void clearBreakpoints() noexcept override { breakpoints_.clear(); }

    void onModuleUnregistered(ModuleId moduleId) noexcept override {
        ++unregisteredNotifications;
        for (auto it = graphs_.begin(); it != graphs_.end();) {
            if (it->second.second == moduleId) {
                it = graphs_.erase(it);
            } else {
                ++it;
            }
        }
        stats_.loadedModules = graphs_.size();
    }

    ScriptRuntimeStats stats() const noexcept override { return stats_; }

    f32 accumulatedDt = 0.0f;
    u32 unregisteredNotifications = 0;

private:
    TypeRegistry* registry_ = nullptr;
    ScriptLimits limits_{};
    IScriptDebugHook* debugHook_ = nullptr;
    std::vector<ScriptBreakpoint> breakpoints_;
    std::unordered_map<u64, std::pair<std::string, ModuleId>> graphs_;
    u64 nextHandle_ = 1;
    ScriptRuntimeStats stats_{};
};

ScriptBreakpoint lineBreakpoint(std::string path, u32 line) {
    ScriptBreakpoint bp;
    bp.virtualPath = std::move(path);
    bp.line = line;
    return bp;
}

ScriptBreakpoint nodeBreakpoint(std::string path, std::string nodeId) {
    ScriptBreakpoint bp;
    bp.virtualPath = std::move(path);
    bp.nodeId = std::move(nodeId);
    return bp;
}

ScriptLoadRequest loadRequest(std::string_view path, cysokl::ByteSpan payload,
                              ScriptSourceKind kind = ScriptSourceKind::TextSource, ModuleId owner = kDefaultModuleId,
                              ScriptContextId context = kDefaultScriptContext) {
    ScriptLoadRequest r;
    r.virtualPath = path;
    r.payload = payload;
    r.kind = kind;
    r.ownerModule = owner;
    r.context = context;
    return r;
}

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(CombatActor, "game.CombatActor");

CYSIGYR_TEST(MultiRuntimeSimultaneousExecutionAndHotReload) {
    TypeRegistry reg;
    const ModuleId gameplayMod = ModuleId::fromName("GameplayPlugin");

    ModuleRegistrationScope gameplayScope(reg, gameplayMod, /*autoUnregister=*/false);
    CYSIGYR_REQUIRE(gameplayScope.reflect<CombatActor>("game.CombatActor", [](auto& type) {
        type.template field<&CombatActor::hp>("hp", 1).flags(FieldFlags::ScriptReadWrite);
        type.template field<&CombatActor::combo>("combo", 2).flags(FieldFlags::ScriptReadWrite);
        type.template method<&CombatActor::applyHit>("applyHit", {"dmg"}).flags(MethodFlags::ScriptCallable);
        type.template signal<&CombatActor::onHit>("onHit", {"dmg"}).flags(SignalFlags::ScriptBindable);
    }).ok());

    ScriptHost host;
    CYSIGYR_REQUIRE(host.initialize(reg).ok());

    auto textRt = std::make_unique<MockTextRuntime>();
    auto* textPtr = textRt.get();
    auto nodalRt = std::make_unique<MockNodalRuntime>();
    auto* nodalPtr = nodalRt.get();

    CYSIGYR_REQUIRE(host.registerRuntime(std::move(textRt)).ok());
    CYSIGYR_REQUIRE(host.registerRuntime(std::move(nodalRt)).ok());
    CYSIGYR_CHECK(host.runtimeCount() == 2);
    CYSIGYR_CHECK(host.findRuntime("mock-text") == textPtr);
    CYSIGYR_CHECK(host.findRuntime("mock-nodal") == nodalPtr);
    CYSIGYR_CHECK(host.findRuntimeForPath("scripts/combat.mscript") == textPtr);
    CYSIGYR_CHECK(host.findRuntimeForPath("graphs/heal.NODAL") == nodalPtr);

    RecordingDebugHook hook;
    host.setDebugHook(&hook);
    host.addBreakpoint(lineBreakpoint("scripts/combat.mscript", 10));
    host.addBreakpoint(nodeBreakpoint("graphs/heal.nodal", "Node_Heal"));

    ScriptLimits tightLimits = ScriptLimits::sandboxed();
    tightLimits.maxInstructions = 1000;
    host.setLimits(tightLimits);

    // Load scripts via extension auto-routing
    const std::string srcV1 = "x1";
    auto textHandleRes = host.loadScriptAuto(
        loadRequest("scripts/combat.mscript", cysokl::toBytes(srcV1), ScriptSourceKind::TextSource, gameplayMod));
    CYSIGYR_REQUIRE(textHandleRes.ok());

    const std::string graphJson = "{\"nodes\":[\"Node_Heal\"]}";
    auto nodalHandleRes = host.loadScriptAuto(
        loadRequest("graphs/heal.nodal", cysokl::toBytes(graphJson), ScriptSourceKind::GraphJson, gameplayMod));
    CYSIGYR_REQUIRE(nodalHandleRes.ok());

    CombatActor actor{};
    f32 observedSignalDmg = 0.0f;
    actor.onHit.connect([&](f32 d) { observedSignalDmg += d; });

    // 1. Text runtime invokes C++ CombatActor::applyHit(15.0f) via TypeRegistry!
    Variant hitArgs[] = {Variant::fromPtr(&actor), Variant(15.0f)};
    auto hitRes = host.invokeExport(textHandleRes.value(), "dealDamage", hitArgs);
    CYSIGYR_REQUIRE(hitRes.ok());
    CYSIGYR_CHECK(std::fabs(hitRes.value().tryGet<f32>().value_or(0.0f) - 85.0f) < 1e-4f);
    CYSIGYR_CHECK(actor.combo == 1);
    CYSIGYR_CHECK(std::fabs(observedSignalDmg - 15.0f) < 1e-4f);

    // 2. Hot-reload text script to "x2" multiplier and invoke again!
    const std::string srcV2 = "x2";
    CYSIGYR_REQUIRE(host.hotReloadScript(
        textHandleRes.value(),
        loadRequest("scripts/combat.mscript", cysokl::toBytes(srcV2), ScriptSourceKind::TextSource, gameplayMod))
                        .ok());
    auto hitRes2 = host.invokeExport(textHandleRes.value(), "dealDamage", hitArgs);
    CYSIGYR_REQUIRE(hitRes2.ok());
    CYSIGYR_CHECK(std::fabs(hitRes2.value().tryGet<f32>().value_or(0.0f) - 55.0f) < 1e-4f);

    // 3. Nodal runtime simultaneously mutates the same C++ CombatActor via TypeRegistry fields!
    Variant healArgs[] = {Variant::fromPtr(&actor), Variant(20.0f)};
    auto healRes = host.invokeExport(nodalHandleRes.value(), "healActor", healArgs);
    CYSIGYR_REQUIRE(healRes.ok());
    CYSIGYR_CHECK(std::fabs(actor.hp - 75.0f) < 1e-4f);

    // 4. Verify breakpoints hit on BOTH text (line 10) AND nodal (Node_Heal)!
    CYSIGYR_CHECK(hook.hitFrames.size() == 3);
    CYSIGYR_CHECK(hook.hitRuntimes[0] == "mock-text" && hook.hitFrames[0].line == 10);
    CYSIGYR_CHECK(hook.hitRuntimes[2] == "mock-nodal" && hook.hitFrames[2].nodeId == "Node_Heal");

    // 5. Verify ScriptLimits enforcement triggers onLimitExceeded
    auto loopRes = host.invokeExport(textHandleRes.value(), "infiniteLoop");
    CYSIGYR_CHECK(loopRes.code() == cysokl::ErrorCode::Timeout);
    CYSIGYR_CHECK(hook.limitReasons.size() == 1);

    // 6. Verify tick() broadcasts to both runtimes
    host.tick(0.016f);
    CYSIGYR_CHECK(std::fabs(textPtr->accumulatedDt - 0.016f) < 1e-5f);
    CYSIGYR_CHECK(std::fabs(nodalPtr->accumulatedDt - 0.016f) < 1e-5f);

    const ScriptRuntimeStats total = host.aggregatedStats();
    CYSIGYR_CHECK(total.loadedModules == 2);
    CYSIGYR_CHECK(total.totalInvocations == 4);
    CYSIGYR_CHECK(total.limitViolations == 1);

    // 7. Hot-Reload C++ module unregistration propagates through TypeRegistry -> ScriptHost -> BOTH runtimes!
    CYSIGYR_CHECK(reg.unregisterModule(gameplayMod) == 1);
    CYSIGYR_CHECK(textPtr->unregisteredNotifications == 1);
    CYSIGYR_CHECK(nodalPtr->unregisteredNotifications == 1);
    CYSIGYR_CHECK(host.aggregatedStats().loadedModules == 0);

    host.shutdown();
    CYSIGYR_CHECK(!host.isInitialized());
}

int main() { return cysigyr::test::runAll("CySigyr.ScriptContractRegression"); }
