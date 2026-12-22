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

A type is refused (`InvalidArgument`, listed by `staticRegistrationFailures()` for a `CYSIGYR_REFLECT`) when two of its
fields share a name or an id, or when two of its methods or signals share a name, and so is an enum with two values of
one name: a lookup would only ever find the first. Overloads therefore need a name each. The message names the type and
the member: `Two methods of game.Foo are named "run" (each overload needs a name of its own)`.

An explicit field id (`type.field<...>("hp", 1)`) must also be unique among the bases of the type: a lookup by id finds
the derived field and never the base's (by name, both are found). Such a type is registered all the same, since the
base may be another author's; `TypeRegistry::fieldIdCollisions()` lists these fields, one line each, and
`registerStaticDeclarations()` logs them as warnings when tracing is on.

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
- `registry.emitSignal` (and `SignalMeta::emit`) reaches every listener or none: it fails when an argument does not convert to its parameter's type, whether or not there are listeners.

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

## The global registry and static declarations

The program owns the global registry. `CYSIGYR_REFLECT` declarations fill nothing before `main`: they wait in a
list until a registry asks for them.

```cpp
int main() {
    cysigyr::GlobalRegistryScope scope; // installs a registry and registers every CYSIGYR_REFLECT
    auto& registry = cysigyr::TypeRegistry::global();
    // ...
}                                       // everything is released here
```

Without the scope: make a `TypeRegistry`, call `TypeRegistry::installGlobal(&registry)` and
`registry.registerStaticDeclarations()`. Declarations are applied sorted by canonical name then module id, so the
result never depends on the link order; a name declared by two modules keeps the lower module id and the other
is listed by `staticRegistrationFailures()`. After `unregisterModule`, `unregisterType` or `clear`, another
`registerStaticDeclarations()` brings the declarations back.

A refused declaration takes the name as soon as the type that held it is removed (`unregisterModule`,
`unregisterType`, or the unloading of its module), and its entry leaves `staticRegistrationFailures()`. A new version
of a module can therefore be loaded before the old one goes: its types replace the old ones when the old module is
unloaded or unregistered, after the listeners (`IModuleLifecycleListener`) have been told of the removal.

## Field views and paths

Every field that is not reached through a virtual base has a byte offset, whatever the type's layout (bases with
fields, a vtable, `std::string` members). Read and write without copying:

```cpp
auto place = registry.fieldView(cysigyr::AnyView::from(creature), "place");      // Result<AnyView>
auto x = registry.fieldView(cysigyr::AnyMutView::from(creature), "place.x");     // Result<AnyMutView>
registry.setFieldPath(cysigyr::AnyMutView::from(creature), "place.y", cysigyr::Variant(2.0));
```

A field behind a virtual base has no offset: `fieldView` fails with `NotSupported`, `getField` / `setField` still
work. A `const` member gives no mutable view (`PermissionDenied`).

`cysokl::String` fields are text in `Variant`, like `std::string`. `cysokl::Vector<T>` fields are named
`cysokl.Vector<T>` (e.g. `cysokl.Vector<f32>`) and expose `FieldMeta::sequence`: `count`, `at(view, i)` (typed
element view) and `resize`.

## Maps and container types (0.2)

`cysokl::HashMap<K, V>` fields are named `cysokl.HashMap<K,V>` and expose `FieldMeta::map` (`MapOps`):

```cpp
const cysigyr::MapOps& ops = *meta->findField("counts")->map;
auto counts = registry.fieldView(cysigyr::AnyMutView::from(inventory), "counts");
ops.insertOrAssign(counts.value().rawPtr(), cysigyr::Variant("sword"), cysigyr::Variant(3)).ignore();
cysigyr::AnyView sword = ops.at(counts.value().asConst(), cysigyr::Variant("sword")); // no allocation
ops.forEach(counts.value().rawPtr(), [](const void* key, const void* value) { return true; });
```

Every `cysokl::Vector` / `cysokl::HashMap` used by a reflected field, parameter or return type is also registered as a
synthetic `TypeMeta` (`TypeFlags::Sequence` / `TypeFlags::Map`, `sequence` / `map` ops) in the module of the
translation unit that uses it. When several modules use the same container type, the lowest module id owns it and
another takes over when it unloads. `TypeMeta::boxCopy` / `boxMove` copy or move any reflected instance into a
`Variant`.

## Callables and reference parameters (0.2)

```cpp
struct EventSource {
    cysigyr::ScriptFunction<int(int)> callback;
    void setCallback(cysigyr::ScriptFunction<int(int)> cb) { callback = std::move(cb); }
    cysigyr::ScriptFunction<int(int)> makeDoubler() { return [](int v) { return v * 2; }; }
    double weigh(const Heavy& heavy);   // bound to the argument's box or pointer view: no copy
    void repair(Heavy& heavy);          // the caller's own object, or the call is refused
};
```

A `T&` parameter is the object the caller points at (0.3): pass `Variant::fromPtr(&object)`, whose type must be exactly
`T`. What the method writes there, the caller sees; plain types work too (`i32&`, `std::string&`, an enum). Anything
else has nowhere to be written and is refused with `InvalidArgument`, before the method runs: a value, a number given by
a script, a read-only pointer (`fromConstPtr`), an object of a derived type, a default value (`paramDefault`) that is
not a pointer. The same rule holds for `ScriptFunction<R(T&)>` and `Signal<T&>`, which hand their caller's object over:
every listener of the signal sees what the previous ones wrote. A script that receives a `T&` receives a typed pointer,
valid during the call only. A method meant for scripts should return its result rather than fill an `i32&`. A `T&` that
a typed pointer cannot designate (a `ScriptFunction`, `long`...) does not compile.

`ParamMeta::callable` and `MethodMeta::returnCallable` describe `ScriptFunction` signatures. Calling a
`ScriptFunction` returns `cysokl::Result<R>`: `InvalidState` once the script that created it has gone. `R` owns what it
holds: a `ScriptFunction` that returns a reference or a `std::string_view` does not compile (return `std::string` or
`cysokl::String`).

## Methods that can refuse (0.2.2)

```cpp
struct Tank {
    cysokl::Result<int> take(int amount);   // the caller receives an int, or the call fails
    cysokl::Status fill(int amount);        // the caller receives nothing, or the call fails
};
```

A bound method may return `cysokl::Status` or `cysokl::Result<T>` (including `Result<void>`). `invoke` gives the
caller a void `Variant` or the `T`, never the `Result`; a failed status is returned as the failure of the call, so a
script host raises it as an error of the script. `MethodMeta::returnTypeId`, `returnCallable` and the container
declaration describe what the caller receives (`void` for `Status`, `T` for `Result<T>`).

## Script attributes (0.2)

```cpp
CYSIGYR_REFLECT(Pos, "game.Pos") {
    type.scriptAttribute(cysigyr::script_attr::kName, "Vector2");
    type.field<&Pos::x>("x", 1).scriptAttribute(cysigyr::script_attr::kName, "X");
    type.field<&Pos::y>("y", 2).scriptAttribute(cysigyr::script_attr::kDeprecated, "use X");
}
CYSIGYR_REFLECT(MathLib, "game.math") { type.flags(cysigyr::TypeFlags::Namespace); /* static methods only */ }
```

Keys and values must be string literals (static storage). Script attributes exist only with
`CYSIGYR_WITH_SCRIPT_BINDINGS`; otherwise `scriptAttribute` discards its arguments.
