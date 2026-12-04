// CySigyr Example - BasicReflectionAndInvoke.cpp
// Demonstrates CYSIGYR_REFLECT, field read/write, method invocation with default args,
// signals, and deterministic .cysigyr.json schema export.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/CySigyr.h"
#include "cysigyr/Macros.h"

#include <cstdio>

using namespace cysigyr;

struct HealthComponent {
    f32 hp = 100.0f;
    f32 maxHp = 100.0f;
    Signal<f32, f32> onDamaged;

    void takeDamage(f32 amount, f32 armorScale = 1.0f) {
        const f32 finalDmg = amount * armorScale;
        hp = hp > finalDmg ? hp - finalDmg : 0.0f;
        onDamaged.emit(finalDmg, hp);
    }
};

CYSIGYR_REFLECT(HealthComponent, "game.HealthComponent") {
    type.flags(TypeFlags::Component | TypeFlags::Scriptable);
    type.field<&HealthComponent::hp>("hp", 1)
        .editor(CYSIGYR_EDITOR_META("Health", "Current HP", 0.0, 100.0))
        .flags(FieldFlags::EditAnywhere | FieldFlags::ScriptReadWrite | FieldFlags::Replicated);
    type.field<&HealthComponent::maxHp>("maxHp", 2)
        .flags(FieldFlags::VisibleAnywhere | FieldFlags::ReadOnly);
    type.method<&HealthComponent::takeDamage>("takeDamage", {"amount", "armorScale"})
        .paramDefault(1, Variant(1.0f))
        .flags(MethodFlags::ScriptCallable | MethodFlags::ServerRpc);
    type.signal<&HealthComponent::onDamaged>("onDamaged", {"damage", "remainingHp"})
        .flags(SignalFlags::ScriptBindable);
}

int main() {
    // The program owns the global registry: GlobalRegistryScope installs one and registers every
    // CYSIGYR_REFLECT declaration into it, and releases everything when main returns.
    GlobalRegistryScope registry;
    TypeRegistry& reg = TypeRegistry::global();
    HealthComponent health{};
    AnyMutView view = AnyMutView::from(health);

    health.onDamaged.connect([](f32 dmg, f32 rem) {
        std::printf("  [signal] took %.1f damage -> remaining HP: %.1f\n", static_cast<double>(dmg),
                    static_cast<double>(rem));
    });

    Variant dmg[] = {Variant(35.0f)};
    reg.invoke(view, "takeDamage", dmg).ignore();

    const f32 currentHp = reg.getField(view, "hp").value().tryGet<f32>().value_or(0.0f);
    std::printf("Reflected hp = %.1f (schemaHash = 0x%016llx)\n", static_cast<double>(currentHp),
                static_cast<unsigned long long>(SchemaExporter::computeSchemaHash(reg)));
    return 0;
}
