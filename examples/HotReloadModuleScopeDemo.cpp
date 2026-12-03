// CySigyr Example - HotReloadModuleScopeDemo.cpp
// Demonstrates ModuleRegistrationScope for Hot-Reload DLL/plugin unloading & reloading.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/CySigyr.h"

#include <cstdio>

using namespace cysigyr;

struct WeaponV1 {
    f32 dps = 25.0f;
};

struct WeaponV2 {
    f32 dps = 40.0f;
    f32 critMultiplier = 2.0f;
};

CYSIGYR_DECLARE_TYPE_NAME(WeaponV1, "plugin.Weapon");
CYSIGYR_DECLARE_TYPE_NAME(WeaponV2, "plugin.Weapon");

int main() {
    TypeRegistry registry;
    const ModuleId weaponPlugin = ModuleId::fromName("WeaponPluginDLL");

    {
        ModuleRegistrationScope scope(registry, weaponPlugin);
        scope.reflect<WeaponV1>("plugin.Weapon", [](auto& type) {
            type.template field<&WeaponV1::dps>("dps", 1);
        }).ignore();
        std::printf("Loaded WeaponPlugin v1 -> fields: %zu\n", registry.findType("plugin.Weapon")->fields.size());
    }
    std::printf("Unloaded WeaponPlugin -> registered: %s\n", registry.findType("plugin.Weapon") ? "yes" : "no");

    {
        ModuleRegistrationScope scope(registry, weaponPlugin);
        scope.reflect<WeaponV2>("plugin.Weapon", [](auto& type) {
            type.template field<&WeaponV2::dps>("dps", 1);
            type.template field<&WeaponV2::critMultiplier>("critMultiplier", 2);
        }).ignore();
        std::printf("Hot-reloaded WeaponPlugin v2 -> fields: %zu\n", registry.findType("plugin.Weapon")->fields.size());
    }
    return 0;
}
