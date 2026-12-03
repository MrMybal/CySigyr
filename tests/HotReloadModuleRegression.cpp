// CySigyr - HotReloadModuleRegression.cpp
// Jalon 1 validation: ModuleRegistrationScope, register -> use -> unregisterModule -> re-register,
// IModuleLifecycleListener notification, signal listener module purge, zero dangling pointers.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"

#include <string>
#include <vector>

using namespace cysigyr;

namespace {

struct PluginCompV1 {
    i32 power = 10;
    Signal<i32> onActivated;
    i32 compute(i32 factor) const noexcept { return power * factor; }
};

struct PluginCompV2 {
    i32 power = 20;
    f32 critChance = 0.25f;
    i32 compute(i32 factor) const noexcept { return power * factor * 2; }
};

struct CoreStableComp {
    u32 version = 1;
};

enum class PluginState : i32 {
    Idle = 0,
    Running = 1,
};

struct RecordingLifecycleListener final : IModuleLifecycleListener {
    std::vector<ModuleId> unregistered;
    void onModuleUnregistered(ModuleId moduleId) noexcept override { unregistered.push_back(moduleId); }
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(PluginCompV1, "plugin.CombatComp");
CYSIGYR_DECLARE_TYPE_NAME(PluginCompV2, "plugin.CombatComp");
CYSIGYR_DECLARE_TYPE_NAME(CoreStableComp, "core.StableComp");
CYSIGYR_DECLARE_TYPE_NAME(PluginState, "plugin.State");

CYSIGYR_TEST(RegisterUnregisterReregisterHotReload) {
    TypeRegistry reg;
    RecordingLifecycleListener listener;
    reg.addModuleListener(&listener);

    const ModuleId coreMod = ModuleId::fromName("CyngineCore");
    const ModuleId pluginMod = ModuleId::fromName("GamePluginDLL");

    ModuleRegistrationScope coreScope(reg, coreMod, /*autoUnregister=*/true);
    CYSIGYR_REQUIRE(coreScope.reflect<CoreStableComp>("core.StableComp", [](auto& type) {
        type.template field<&CoreStableComp::version>("version", 1);
    }).ok());

    // Cycle 1: load plugin V1
    {
        ModuleRegistrationScope pluginScope(reg, pluginMod, /*autoUnregister=*/true);
        CYSIGYR_REQUIRE(pluginScope.reflect<PluginCompV1>("plugin.CombatComp", [](auto& type) {
            type.template field<&PluginCompV1::power>("power", 1);
            type.template method<&PluginCompV1::compute>("compute", {"factor"})
                .flags(MethodFlags::ScriptCallable);
            type.template signal<&PluginCompV1::onActivated>("onActivated", {"value"});
        }).ok());
        CYSIGYR_REQUIRE(pluginScope.reflectEnum<PluginState>("plugin.State", [](auto& e) {
            e.value("Idle", PluginState::Idle).value("Running", PluginState::Running);
        }).ok());

        CYSIGYR_CHECK(reg.typeCount() == 2);
        CYSIGYR_CHECK(reg.enumCount() == 1);

        PluginCompV1 v1{};
        v1.power = 15;
        AnyMutView view = AnyMutView::from(v1);
        CYSIGYR_CHECK(reg.getField(view, "power").value().tryGet<i32>() == 15);
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        Variant arg[] = {Variant(static_cast<i32>(3))};
        CYSIGYR_CHECK(reg.invoke(view, "compute", arg).value().tryGet<i32>() == 45);
#endif
    }
    // pluginScope destroyed -> pluginMod unregistered automatically!
    CYSIGYR_CHECK(reg.findType("plugin.CombatComp") == nullptr);
    CYSIGYR_CHECK(reg.findEnum("plugin.State") == nullptr);
    CYSIGYR_CHECK(reg.findType("core.StableComp") != nullptr); // Core untouched!
    CYSIGYR_CHECK(reg.typeCount() == 1);
    CYSIGYR_CHECK(reg.enumCount() == 0);
    CYSIGYR_REQUIRE(listener.unregistered.size() == 1);
    CYSIGYR_CHECK(listener.unregistered[0] == pluginMod);

    // Cycle 2: hot-reload plugin V2 with new field & new method behavior
    {
        ModuleRegistrationScope pluginScopeV2(reg, pluginMod, /*autoUnregister=*/true);
        CYSIGYR_REQUIRE(pluginScopeV2.reflect<PluginCompV2>("plugin.CombatComp", [](auto& type) {
            type.template field<&PluginCompV2::power>("power", 1);
            type.template field<&PluginCompV2::critChance>("critChance", 2);
            type.template method<&PluginCompV2::compute>("compute", {"factor"})
                .flags(MethodFlags::ScriptCallable);
        }).ok());

        PluginCompV2 v2{};
        AnyMutView view = AnyMutView::from(v2);
        CYSIGYR_CHECK(reg.getField(view, "critChance").value().tryGet<f32>() == 0.25f);
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        Variant arg[] = {Variant(static_cast<i32>(3))};
        CYSIGYR_CHECK(reg.invoke(view, "compute", arg).value().tryGet<i32>() == 120);
#endif
    }
    CYSIGYR_CHECK(reg.findType("plugin.CombatComp") == nullptr);
    CYSIGYR_CHECK(listener.unregistered.size() == 2);

    // Stress 25 rapid hot-reload cycles (great for ASan/UBSan leak & dangling check)
    for (int i = 0; i < 25; ++i) {
        ModuleRegistrationScope scope(reg, pluginMod, /*autoUnregister=*/false);
        CYSIGYR_REQUIRE(scope.reflect<PluginCompV1>("plugin.CombatComp", [](auto& type) {
            type.template field<&PluginCompV1::power>("power", 1);
        }).ok());
        CYSIGYR_CHECK(reg.findType("plugin.CombatComp") != nullptr);
        const usize removed = reg.unregisterModule(pluginMod);
        CYSIGYR_CHECK(removed == 1);
        CYSIGYR_CHECK(reg.findType("plugin.CombatComp") == nullptr);
    }

    reg.removeModuleListener(&listener);
}

CYSIGYR_TEST(SignalDisconnectsUnloadedModuleListeners) {
    PluginCompV1 comp{};
    const ModuleId modA = ModuleId::fromName("PluginA");
    const ModuleId modB = ModuleId::fromName("PluginB");

    int countA = 0;
    int countB = 0;
    comp.onActivated.connect([&](i32) { ++countA; }, modA);
    comp.onActivated.connect([&](i32) { ++countB; }, modB);

    comp.onActivated.emit(1);
    CYSIGYR_CHECK(countA == 1 && countB == 1);

    // Unload PluginA -> its callback is removed, PluginB keeps firing
    const usize removed = comp.onActivated.disconnectModule(modA);
    CYSIGYR_CHECK(removed == 1);

    comp.onActivated.emit(2);
    CYSIGYR_CHECK(countA == 1 && countB == 2);
}

int main() { return cysigyr::test::runAll("CySigyr.HotReloadModuleRegression"); }
