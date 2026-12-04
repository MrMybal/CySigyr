// CySigyr - ReflectionRegression.cpp
// Jalon 1 validation: CYSIGYR_REFLECT, enums/bitflags, single & multiple inheritance,
// fields, read-only enforcement, methods + default params + const/static, signals, factory, threading.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"
#include "cysigyr/Macros.h"

#include <atomic>
#include <cmath>
#include <string>
#include <thread>
#include <vector>

using namespace cysigyr;

namespace {

enum class DamageElement : i32 {
    Physical = 0,
    Fire = 1,
    Ice = 2,
    Lightning = 3,
};

enum class AbilityFlags : u32 {
    None = 0,
    Instant = 1u << 0,
    Channeled = 1u << 1,
    Interruptible = 1u << 2,
    IgnoreArmor = 1u << 3,
};

struct HealthComponent {
    f32 hp = 100.0f;
    f32 maxHp = 100.0f;
    i32 armor = 10;
    DamageElement resistance = DamageElement::Physical;
    Signal<f32, f32> onDamaged;

    void takeDamage(f32 amount, f32 multiplier = 1.0f) {
        const f32 delta = amount * multiplier;
        hp -= delta;
        if (hp < 0.0f) {
            hp = 0.0f;
        }
        onDamaged.emit(delta, hp);
    }

    [[nodiscard]] bool isAlive() const noexcept { return hp > 0.0f; }

    [[nodiscard]] static f32 clampHp(f32 value, f32 ceiling) noexcept {
        if (value < 0.0f) {
            return 0.0f;
        }
        return value > ceiling ? ceiling : value;
    }
};

struct Identifiable {
    u64 id = 42;
    [[nodiscard]] u64 getId() const noexcept { return id; }
};

struct NamedBase {
    std::string label = "unnamed";
    void setLabel(std::string_view v) { label = std::string(v); }
};

// Multiple inheritance: NamedBase has non-zero offset inside BossComponent!
struct BossComponent : Identifiable, NamedBase {
    i32 phase = 1;
    i32 advancePhase(i32 step = 1) {
        phase += step;
        return phase;
    }
};

} // namespace

CYSIGYR_REFLECT_ENUM(DamageElement, "game.DamageElement") {
    enumType.value("Physical", DamageElement::Physical)
        .value("Fire", DamageElement::Fire)
        .value("Ice", DamageElement::Ice)
        .value("Lightning", DamageElement::Lightning);
}

CYSIGYR_REFLECT_ENUM(AbilityFlags, "game.AbilityFlags") {
    enumType.bitflags(true)
        .value("None", AbilityFlags::None)
        .value("Instant", AbilityFlags::Instant)
        .value("Channeled", AbilityFlags::Channeled)
        .value("Interruptible", AbilityFlags::Interruptible)
        .value("IgnoreArmor", AbilityFlags::IgnoreArmor);
}

// Section 4.1 verbatim-style reflection declaration
CYSIGYR_REFLECT(HealthComponent, "game.HealthComponent") {
    type.flags(TypeFlags::Component | TypeFlags::Scriptable)
        .editor(CYSIGYR_EDITOR_META("Gameplay", "Tracks entity health and damage events"))
        .attribute("Icon", "heart");

    type.field<&HealthComponent::hp>("hp", 1)
        .editor(CYSIGYR_EDITOR_META("Health", "Current HP", 0.0, 100.0))
        .flags(FieldFlags::EditAnywhere | FieldFlags::ScriptReadWrite | FieldFlags::Replicated)
        .serialization(CYSIGYR_SERIALIZATION_META(1, 0, true));

    type.field<&HealthComponent::maxHp>("maxHp", 2)
        .flags(FieldFlags::VisibleAnywhere | FieldFlags::ReadOnly);

    type.field<&HealthComponent::armor>("armor", 3)
        .flags(FieldFlags::EditAnywhere);

    type.field<&HealthComponent::resistance>("resistance", 4)
        .flags(FieldFlags::EditAnywhere);

    type.method<&HealthComponent::takeDamage>("takeDamage", {"amount", "multiplier"})
        .paramDefault(1, Variant(1.0f))
        .flags(MethodFlags::ScriptCallable | MethodFlags::ServerRpc);

    type.method<&HealthComponent::isAlive>("isAlive")
        .flags(MethodFlags::ScriptCallable | MethodFlags::Pure);

    type.method<&HealthComponent::clampHp>("clampHp", {"value", "ceiling"})
        .flags(MethodFlags::ScriptCallable | MethodFlags::Pure);

    type.signal<&HealthComponent::onDamaged>("onDamaged", {"delta", "newHp"})
        .flags(SignalFlags::ScriptBindable | SignalFlags::EditorVisible);
}

CYSIGYR_REFLECT(Identifiable, "game.Identifiable") {
    type.field<&Identifiable::id>("id", 1);
    type.method<&Identifiable::getId>("getId").flags(MethodFlags::ScriptCallable);
}

CYSIGYR_REFLECT(NamedBase, "game.NamedBase") {
    type.field<&NamedBase::label>("label", 1);
    type.method<&NamedBase::setLabel>("setLabel", {"value"}).flags(MethodFlags::ScriptCallable);
}

CYSIGYR_REFLECT(BossComponent, "game.BossComponent") {
    type.base<Identifiable>()
        .base<NamedBase>()
        .flags(TypeFlags::Component);
    type.field<&BossComponent::phase>("phase", 10);
    type.method<&BossComponent::advancePhase>("advancePhase", {"step"})
        .paramDefault(0, Variant(static_cast<i32>(1)))
        .flags(MethodFlags::ScriptCallable);
}

CYSIGYR_TEST(EnumAndBitFlagsReflection) {
    TypeRegistry& reg = TypeRegistry::global();
    const EnumMeta* elem = reg.findEnum<DamageElement>();
    CYSIGYR_REQUIRE(elem != nullptr);
    CYSIGYR_CHECK(elem->canonicalName == "game.DamageElement");
    CYSIGYR_CHECK(!elem->isBitFlags);
    CYSIGYR_CHECK(elem->toString(static_cast<i64>(DamageElement::Fire)) == std::string_view("Fire"));
    CYSIGYR_CHECK(elem->fromString("Lightning") == static_cast<i64>(DamageElement::Lightning));
    CYSIGYR_CHECK(!elem->fromString("Unknown").has_value());
    CYSIGYR_CHECK(elem->isValidValue(2));
    CYSIGYR_CHECK(!elem->isValidValue(99));

    const EnumMeta* flags = reg.findEnum("game.AbilityFlags");
    CYSIGYR_REQUIRE(flags != nullptr);
    CYSIGYR_CHECK(flags->isBitFlags);
    const auto parsed = flags->fromString("Instant | IgnoreArmor");
    CYSIGYR_REQUIRE(parsed.has_value());
    CYSIGYR_CHECK(*parsed == static_cast<i64>(static_cast<u32>(AbilityFlags::Instant) |
                                              static_cast<u32>(AbilityFlags::IgnoreArmor)));
    CYSIGYR_CHECK(flags->formatValue(*parsed) == "Instant | IgnoreArmor");
    CYSIGYR_CHECK(flags->isValidValue(*parsed));
    CYSIGYR_CHECK(!flags->isValidValue(1 << 20));
}

CYSIGYR_TEST(FieldsMethodsAndDefaults) {
    TypeRegistry& reg = TypeRegistry::global();
    const TypeMeta* meta = reg.findType<HealthComponent>();
    CYSIGYR_REQUIRE(meta != nullptr);
    CYSIGYR_CHECK(meta->id == TypeId::fromName("game.HealthComponent"));
    CYSIGYR_CHECK(cysokl::hasAll(meta->flags, TypeFlags::Component | TypeFlags::Scriptable));

    const FieldMeta* hpField = meta->findFieldById(FieldId(1));
    CYSIGYR_REQUIRE(hpField != nullptr);
    CYSIGYR_CHECK(hpField->name == "hp");
    CYSIGYR_CHECK(hpField->defaultValue.tryGet<f32>() == 100.0f);
#if CYSIGYR_WITH_EDITOR_META
    CYSIGYR_CHECK(std::string_view(hpField->editor.category) == "Health");
    CYSIGYR_CHECK(hpField->editor.hasRange && hpField->editor.maxValue == 100.0);
    CYSIGYR_CHECK(meta->attributes.get("Icon") == "heart");
#endif
#if CYSIGYR_WITH_SERIALIZATION_META
    CYSIGYR_CHECK(hpField->serialization.version == 1 && hpField->serialization.required);
#endif

    HealthComponent comp{};
    AnyMutView view = AnyMutView::from(comp);

    // Get / Set field
    auto hpVal = reg.getField(view, "hp");
    CYSIGYR_REQUIRE(hpVal.ok());
    CYSIGYR_CHECK(hpVal.value().tryGet<f32>() == 100.0f);

    CYSIGYR_CHECK(reg.setField(view, "hp", Variant(75.5f)).ok());
    CYSIGYR_CHECK(comp.hp == 75.5f);

    // Read-only field must reject writes
    CYSIGYR_CHECK(reg.setField(view, "maxHp", Variant(200.0f)).code() == cysokl::ErrorCode::PermissionDenied);
    CYSIGYR_CHECK(comp.maxHp == 100.0f);

    // Enum field set/get
    CYSIGYR_CHECK(reg.setField(view, "resistance", Variant::fromEnum(DamageElement::Ice)).ok());
    CYSIGYR_CHECK(comp.resistance == DamageElement::Ice);

#if CYSIGYR_WITH_SCRIPT_BINDINGS
    // Invoke with default parameter omitted (multiplier defaults to 1.0f)
    Variant dmgArgs1[] = {Variant(25.5f)};
    CYSIGYR_CHECK(reg.invoke(view, "takeDamage", dmgArgs1).ok());
    CYSIGYR_CHECK(std::fabs(comp.hp - 50.0f) < 1e-4f);

    // Invoke with explicit multiplier (and implicit int -> float coercion from scripts)
    Variant dmgArgs2[] = {Variant(static_cast<i32>(10)), Variant(2.0)};
    CYSIGYR_CHECK(reg.invoke(view, "takeDamage", dmgArgs2).ok());
    CYSIGYR_CHECK(std::fabs(comp.hp - 30.0f) < 1e-4f);

    // Missing required argument fails cleanly
    CYSIGYR_CHECK(reg.invoke(view, "takeDamage", {}).failed());

    // Const method on read-only AnyView
    auto aliveRes = reg.invokeConst(AnyView::from(comp), "isAlive");
    CYSIGYR_REQUIRE(aliveRes.ok());
    CYSIGYR_CHECK(aliveRes.value().tryGet<bool>() == true);

    // Non-const method on read-only AnyView must fail with PermissionDenied
    CYSIGYR_CHECK(reg.invokeConst(AnyView::from(comp), "takeDamage", dmgArgs1).code() ==
                  cysokl::ErrorCode::PermissionDenied);

    // Static method invocation
    Variant clampArgs[] = {Variant(150.0f), Variant(100.0f)};
    auto clamped = reg.invokeStatic(TypeId::of<HealthComponent>(), "clampHp", clampArgs);
    CYSIGYR_REQUIRE(clamped.ok());
    CYSIGYR_CHECK(clamped.value().tryGet<f32>() == 100.0f);
#endif
}

CYSIGYR_TEST(SignalsConnectEmitAndDisconnect) {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    TypeRegistry& reg = TypeRegistry::global();
    HealthComponent comp{};
    AnyMutView view = AnyMutView::from(comp);

    f32 cppLastDelta = 0.0f;
    f32 cppLastHp = 0.0f;
    const SignalConnectionId cppConn = comp.onDamaged.connect([&](f32 delta, f32 newHp) {
        cppLastDelta = delta;
        cppLastHp = newHp;
    });

    struct ScriptCapture {
        int callCount = 0;
        f32 lastDelta = 0.0f;
        f32 lastHp = 0.0f;
    } capture{};

    const ModuleId scriptMod = ModuleId::fromName("script.combat");
    auto dynConnRes = reg.connectSignal(
        view, "onDamaged",
        [](void* ud, cysokl::Span<const Variant> args) noexcept {
            auto* cap = static_cast<ScriptCapture*>(ud);
            ++cap->callCount;
            if (args.size() == 2) {
                cap->lastDelta = args[0].asF64().value_or(0.0) > 0.0 ? static_cast<f32>(*args[0].asF64()) : 0.0f;
                cap->lastHp = static_cast<f32>(args[1].asF64().value_or(0.0));
            }
        },
        &capture, scriptMod);
    CYSIGYR_REQUIRE(dynConnRes.ok());

    // C++ emit reaches BOTH C++ lambda and dynamic script listener
    comp.takeDamage(30.0f);
    CYSIGYR_CHECK(std::fabs(cppLastDelta - 30.0f) < 1e-4f);
    CYSIGYR_CHECK(std::fabs(cppLastHp - 70.0f) < 1e-4f);
    CYSIGYR_CHECK(capture.callCount == 1);
    CYSIGYR_CHECK(std::fabs(capture.lastHp - 70.0f) < 1e-4f);

    // Dynamic emit reaches BOTH listeners too
    Variant emitArgs[] = {Variant(5.0f), Variant(65.0f)};
    CYSIGYR_CHECK(reg.emitSignal(view, "onDamaged", emitArgs).ok());
    CYSIGYR_CHECK(capture.callCount == 2);
    CYSIGYR_CHECK(std::fabs(cppLastHp - 65.0f) < 1e-4f);

    // Disconnect dynamic listener & verify C++ listener still works
    CYSIGYR_CHECK(reg.disconnectSignal(view, "onDamaged", dynConnRes.value()).ok());
    comp.takeDamage(10.0f);
    CYSIGYR_CHECK(capture.callCount == 2);
    CYSIGYR_CHECK(std::fabs(cppLastHp - 60.0f) < 1e-4f);

    CYSIGYR_CHECK(comp.onDamaged.disconnect(cppConn));
#endif
}

CYSIGYR_TEST(MultipleInheritanceAndFactory) {
    TypeRegistry& reg = TypeRegistry::global();
    CYSIGYR_CHECK(reg.isDerivedFrom(TypeId::of<BossComponent>(), TypeId::of<Identifiable>()));
    CYSIGYR_CHECK(reg.isDerivedFrom(TypeId::of<BossComponent>(), TypeId::of<NamedBase>()));
    CYSIGYR_CHECK(!reg.isDerivedFrom(TypeId::of<Identifiable>(), TypeId::of<BossComponent>()));

    const TypeMeta* bossMeta = reg.findType<BossComponent>();
    CYSIGYR_REQUIRE(bossMeta != nullptr);
    CYSIGYR_REQUIRE(bossMeta->canCreate());

    // Factory createInstance / destroyInstance
    AnyMutView instance = bossMeta->createInstance();
    CYSIGYR_REQUIRE(instance.isValid());
    CYSIGYR_CHECK(instance.is<BossComponent>());

    // Access fields on BOTH base classes (including non-zero offset NamedBase!)
    CYSIGYR_CHECK(reg.setField(instance, "id", Variant(static_cast<u64>(9001))).ok());
    CYSIGYR_CHECK(reg.setField(instance, "label", Variant::fromOwnedString("DragonLord")).ok());
    CYSIGYR_CHECK(reg.setField(instance, "phase", Variant(static_cast<i32>(2))).ok());

    CYSIGYR_CHECK(reg.getField(instance, "id").value().tryGet<u64>() == 9001ull);
    CYSIGYR_CHECK(reg.getField(instance, "label").value().asStringView() == std::string_view("DragonLord"));
    CYSIGYR_CHECK(reg.getField(instance, "phase").value().tryGet<i32>() == 2);

    // castToBase pointer adjustment verification
    AnyMutView namedView = reg.castToBase(instance, TypeId::of<NamedBase>());
    CYSIGYR_REQUIRE(namedView.isValid());
    auto* namedPtr = namedView.tryAs<NamedBase>();
    CYSIGYR_REQUIRE(namedPtr != nullptr);
    CYSIGYR_CHECK(namedPtr->label == "DragonLord");

#if CYSIGYR_WITH_SCRIPT_BINDINGS
    // Invoke inherited methods from BOTH bases + derived method with default param
    auto idRes = reg.invokeConst(instance, "getId");
    CYSIGYR_REQUIRE(idRes.ok());
    CYSIGYR_CHECK(idRes.value().tryGet<u64>() == 9001ull);

    Variant labelArg[] = {Variant("AncientDragon")};
    CYSIGYR_CHECK(reg.invoke(instance, "setLabel", labelArg).ok());
    CYSIGYR_CHECK(namedPtr->label == "AncientDragon");

    auto phaseRes = reg.invoke(instance, "advancePhase");
    CYSIGYR_REQUIRE(phaseRes.ok());
    CYSIGYR_CHECK(phaseRes.value().tryGet<i32>() == 3);
#endif

    bossMeta->destroyInstance(instance);
}

CYSIGYR_TEST(ConcurrentRegistryReads) {
    TypeRegistry& reg = TypeRegistry::global();
    std::atomic<bool> ok{true};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&]() {
            HealthComponent local{};
            AnyMutView view = AnyMutView::from(local);
            for (int i = 0; i < 500; ++i) {
                const TypeMeta* m = reg.findType<HealthComponent>();
                if (m == nullptr) {
                    ok.store(false, std::memory_order_relaxed);
                    return;
                }
                auto r = reg.getField(view, "hp");
                if (r.failed() || r.value().tryGet<f32>() != 100.0f) {
                    ok.store(false, std::memory_order_relaxed);
                    return;
                }
            }
        });
    }
    for (auto& th : threads) {
        th.join();
    }
    CYSIGYR_CHECK(ok.load());
}

int main() {
    // The host owns the global registry: installed here, with every CYSIGYR_REFLECT declaration registered,
    // and destroyed (nothing left allocated) when main returns.
    const cysigyr::GlobalRegistryScope registry;
    return cysigyr::test::runAll("CySigyr.ReflectionRegression");
}
