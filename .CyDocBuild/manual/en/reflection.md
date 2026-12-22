---
id: reflection
title: Fields, methods and signals
description: Declare canonical types and access their reflected members safely.
section: Public API
parent: architecture
order: 30
revision: 4
---

## Declare members {#declarations}

Include `<cysigyr/CySigyr.h>` and `<cysigyr/Macros.h>`. Give each reflected type a stable, explicit canonical name. `TypeId` hashes that name with XXH64; it does not depend on compiler-generated `typeid(T).name()` strings.

```cpp
struct Health {
    float hp = 100.0f;
    cysigyr::Signal<float> changed;
    void damage(float amount, float scale = 1.0f) {
        hp -= amount * scale;
        changed.emit(hp);
    }
};

CYSIGYR_REFLECT(Health, "game.Health") {
    type.field<&Health::hp>("hp", 1)
        .flags(cysigyr::FieldFlags::EditAnywhere |
               cysigyr::FieldFlags::ScriptReadWrite);
    type.method<&Health::damage>("damage", {"amount", "scale"})
        .paramDefault(1, cysigyr::Variant(1.0f));
    type.signal<&Health::changed>("changed", {"hp"});
}
```

Field IDs are explicit and should remain stable for persisted schemas. Default method parameters are registered by zero-based parameter index. Editor metadata uses `CYSIGYR_EDITOR_META(...)`; serialization metadata uses `CYSIGYR_SERIALIZATION_META(...)` so stripped builds can discard them.

## Global registry {#global-registry}

The program owns the global registry: `CYSIGYR_REFLECT` declarations fill nothing before `main` and wait in a list. A `cysigyr::GlobalRegistryScope` at the top of `main` installs a registry, registers every declaration and releases everything at the end of `main`. A host can do the same by hand: make a `TypeRegistry`, call `TypeRegistry::installGlobal(&registry)` and `registry.registerStaticDeclarations()`. `TypeRegistry::global()` stops the program if no registry is installed. Declarations are registered sorted by canonical name then module id, so the link order never changes the result.

## Access and invoke {#dispatch}

```cpp
Health health;
auto& registry = cysigyr::TypeRegistry::global();
auto object = cysigyr::AnyMutView::from(health);
cysigyr::Variant args[] = {cysigyr::Variant(25.0f)};
auto invoked = registry.invoke(object, "damage", args);
if (!invoked.ok()) return 1;
auto hp = registry.getField(object, "hp");
if (!hp.ok()) return 2;
```

The registered default supplies `scale = 1.0f`. Check each status and verify `tryGet<T>()` before using its value. Name-based lookup is convenient; stable `FieldId` / `MethodId` overloads support repeated dispatch. Inspect `staticRegistrationFailures()` for registration errors that occurred before `main()`.

## Names across translation units {#names}

When code calls `TypeId::of<T>()` or `AnyView::from(object)` outside the translation unit containing its registration, declare the canonical name at global scope in the type header:

```cpp
CYSIGYR_DECLARE_TYPE_NAME(game::HealthComponent, "game.HealthComponent");
```

The registration's name must match. Declare enums with `CYSIGYR_REFLECT_ENUM` and add named values through `enumType.value(...)`.

## Inheritance and lifetime {#inheritance}

`type.base<Base>()` registers a non-virtual base. Registry field/method/signal operations traverse registered bases and adjust the object view. `isDerivedFrom` tests ancestry and `castToBase` produces an adjusted view. Multiple non-virtual inheritance is supported; virtual bases are not supported.

Prefer registry dispatch for inherited members. Calling a cached `FieldMeta` or `MethodMeta` directly requires a view of its declaring type. Use shared metadata lookups when another thread can unregister types, and keep the object itself alive throughout the call. See [module lifecycle](doc:hot-reload).

## Callables, containers and script attributes {#extensions}

Methods can take and return `cysigyr::ScriptFunction<R(Args...)>`; `ParamMeta::callable` and `MethodMeta::returnCallable` describe the signature and the schema exports it. `const T&` parameters of boxed types bind to the argument's storage or pointer view without a copy. A `T&` parameter is the caller's own object: pass `Variant::fromPtr(&object)` with exactly that type. The method's writes are then visible to the caller; a value, a number or a read-only pointer is refused with `InvalidArgument`. `ScriptFunction<R(T&)>` and `Signal<T&>` follow the same rule. See [callables](doc:scripting#callables).

A method may return `cysokl::Status` or `cysokl::Result<T>` (0.2.2): the caller of `invoke` receives nothing (a void `Variant`) or the `T`, and a failed status is the failure of the call itself, which a script language raises as an error of the script. `MethodMeta::returnTypeId` names what the caller receives: `void` for `Status` and `Result<void>`, `T` for `Result<T>`.

`cysokl::Vector<T>` and `cysokl::HashMap<K, V>` fields, parameters and return types are reflected as containers: `FieldMeta::sequence` (`SequenceOps`) and `FieldMeta::map` (`MapOps`: lookup by `Variant` key, insert or assign, erase, clear, visit without allocating). Each container type used by a module is also registered as a synthetic `TypeMeta` named `cysokl.Vector<T>` or `cysokl.HashMap<K,V>`, with `TypeFlags::Sequence` or `TypeFlags::Map`. Every reflected type has `TypeMeta::boxCopy` / `boxMove` to copy or move an instance into a `Variant`.

`scriptAttribute(key, value)` on type, field, method, signal and enum builders records script-facing names and deprecations (`cysigyr::script_attr::kName`, `kLibrary`, `kHidden`, `kDeprecated`, `kDeprecatedSince`, `kDeprecatedReplacement`). They exist only with script bindings and appear as `"scriptAttributes"` in the schema. `TypeFlags::Namespace` marks a type that only groups static functions.
