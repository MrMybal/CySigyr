# Reflection API Guide

## Declaring Reflected Types & Enums

```cpp
#include <cysigyr/Macros.h>

enum class DamageElement : cysigyr::i32 { Physical = 0, Fire = 1, Ice = 2 };

struct HealthComponent {
    cysigyr::f32 hp = 100.0f;
    cysigyr::Signal<cysigyr::f32, cysigyr::f32> onDamaged;

    void takeDamage(cysigyr::f32 amount, cysigyr::f32 mult = 1.0f) {
        hp -= amount * mult;
        onDamaged.emit(amount * mult, hp);
    }
};

CYSIGYR_REFLECT_ENUM(DamageElement, "game.DamageElement") {
    enumType.value("Physical", DamageElement::Physical)
        .value("Fire", DamageElement::Fire)
        .value("Ice", DamageElement::Ice);
}

CYSIGYR_REFLECT(HealthComponent, "game.HealthComponent") {
    type.flags(cysigyr::TypeFlags::Component | cysigyr::TypeFlags::Scriptable);
    type.field<&HealthComponent::hp>("hp", 1)
        .editor(CYSIGYR_EDITOR_META("Health", "Current HP", 0.0, 100.0))
        .flags(cysigyr::FieldFlags::EditAnywhere | cysigyr::FieldFlags::ScriptReadWrite |
               cysigyr::FieldFlags::Replicated)
        .serialization(CYSIGYR_SERIALIZATION_META(1, 0, true));
    type.method<&HealthComponent::takeDamage>("takeDamage", {"amount", "mult"})
        .paramDefault(1, cysigyr::Variant(1.0f))
        .flags(cysigyr::MethodFlags::ScriptCallable | cysigyr::MethodFlags::ServerRpc);
    type.signal<&HealthComponent::onDamaged>("onDamaged", {"delta", "newHp"})
        .flags(cysigyr::SignalFlags::ScriptBindable);
}
```

## Header Type-Name Pinning

When `TypeId::of<MyType>()` or `AnyView::from(obj)` is used in translation units that do not contain `CYSIGYR_REFLECT`, declare the canonical name once in the type's header at global scope:

```cpp
CYSIGYR_DECLARE_TYPE_NAME(game::HealthComponent, "game.HealthComponent");
```

`CYSIGYR_REFLECT` automatically checks via `static_assert` that the names match.

## Inheritance & Casting

Register bases with `type.base<BaseClass>()` (supports single and multiple inheritance with exact pointer offset adjustment; the base must be non-virtual). Members declared in a base can also be registered directly on the derived type with `type.field<&Derived::inheritedMember>(...)`:
- `registry.isDerivedFrom(derivedId, baseId)`
- `registry.castToBase(anyView, baseId)` / `registry.castToBase(anyMutView, baseId)`
- `registry.getField`, `setField`, `invoke`, `invokeConst`, `connectSignal`, `emitSignal` automatically traverse base classes and adjust `this`.

## Hot-Reload with `ModuleRegistrationScope`

```cpp
const cysigyr::ModuleId mod = cysigyr::ModuleId::fromName("GameplayPlugin");
cysigyr::ModuleRegistrationScope scope(cysigyr::TypeRegistry::global(), mod);
scope.reflect<MyType>("plugin.MyType", [](auto& type) {
    type.template field<&MyType::value>("value", 1);
});
// On DLL unload (or scope destruction), registry.unregisterModule(mod) purges all types/enums
// and notifies ScriptHost::onModuleUnregistered(mod).
```

Alternatively, define `-DCYSIGYR_CURRENT_MODULE_NAME="MyPlugin"` on a plugin target so all `CYSIGYR_REFLECT` macros in that plugin automatically tag their types with that `ModuleId`.
