// CySigyr - AuditRegression.cpp
// Regression tests for the findings of the 2026-12 code audit (see AUDIT.md). Each test names the
// audit item it locks down.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"
#include "cysigyr/Macros.h"
#include "cysigyr/c_api/cysigyr_c.h"

#include <atomic>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

using namespace cysigyr;

namespace {

// ---------------------------------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------------------------------

struct AuditChat {
    Signal<std::string, std::string> onMessage;
};

struct AuditCounted {
    static inline int constructions = 0;
    AuditCounted() { ++constructions; }
    f32 a = 1.0f;
    f32 b = 2.0f;
    f32 c = 3.0f;
};

struct AuditRanged {
    f32 value = 0.5f;
    i32 add(i32 x) const { return static_cast<i32>(value * 10.0f) + x; }
};

struct AuditOther {
    i32 x = 7;
};

struct AuditBase {
    i32 hp = 42;
};

struct AuditDerived : AuditBase {
    i32 mp = 9;
};

struct AuditVictim {
    i32 x = 1;
};

} // namespace

CYSIGYR_REFLECT(AuditChat, "audit.Chat") {
    type.signal<&AuditChat::onMessage>("onMessage", {"from", "text"});
}

CYSIGYR_REFLECT(AuditCounted, "audit.Counted") {
    type.field<&AuditCounted::a>("a");
    type.field<&AuditCounted::b>("b");
    type.field<&AuditCounted::c>("c");
}

CYSIGYR_REFLECT(AuditRanged, "audit.Ranged") {
    type.field<&AuditRanged::value>("value").editor(CYSIGYR_EDITOR_META("Audit", "Ranged value", 0.5, 1.5));
    type.method<&AuditRanged::add>("add", {"x"}).flags(MethodFlags::ScriptCallable);
}

CYSIGYR_REFLECT(AuditOther, "audit.Other") { type.field<&AuditOther::x>("x"); }

// 1.7: field<&Derived::inheritedMember>() used to be a hard compile error.
CYSIGYR_REFLECT(AuditDerived, "audit.Derived") {
    type.field<&AuditDerived::hp>("hp");
    type.field<&AuditDerived::mp>("mp");
}

CYSIGYR_DECLARE_TYPE_NAME(AuditVictim, "audit.Victim");

// ---------------------------------------------------------------------------------------------------
// 1.1 Signal re-entrancy
// ---------------------------------------------------------------------------------------------------

namespace {

struct SlotState {
    bool destroyed = false;
    bool calledAfterDestroy = false;
    int calls = 0;
};

Signal<i32>* gSignal = nullptr;
SignalConnectionId gVictimId = 0;
SignalConnectionId gSelfId = 0;

void disconnectVictim(void*, cysokl::Span<const Variant>) noexcept { (void)gSignal->disconnect(gVictimId); }
void disconnectSelf(void*, cysokl::Span<const Variant>) noexcept { (void)gSignal->disconnect(gSelfId); }

void victim(void* ud, cysokl::Span<const Variant>) noexcept {
    auto* s = static_cast<SlotState*>(ud);
    ++s->calls;
    if (s->destroyed) {
        s->calledAfterDestroy = true;
    }
}

void markDestroyed(void* ud) noexcept { static_cast<SlotState*>(ud)->destroyed = true; }

int gLateCalls = 0;
void lateSlot(void*, cysokl::Span<const Variant>) noexcept { ++gLateCalls; }
void connectDuringEmit(void*, cysokl::Span<const Variant>) noexcept { (void)gSignal->connectRaw(&lateSlot); }

} // namespace

CYSIGYR_TEST(Audit_1_1_DisconnectOtherSlotDuringEmit) {
    Signal<i32> sig;
    gSignal = &sig;
    SlotState state{};
    (void)sig.connectRaw(&disconnectVictim);
    gVictimId = sig.connectRaw(&victim, &state, kDefaultModuleId, &markDestroyed);

    sig.emit(1);
    CYSIGYR_CHECK(state.calls == 0);
    CYSIGYR_CHECK(!state.calledAfterDestroy);
    CYSIGYR_CHECK(state.destroyed); // userData released once the emit unwound
    CYSIGYR_CHECK(sig.listenerCount() == 1);
    gSignal = nullptr;
}

CYSIGYR_TEST(Audit_1_1_DisconnectSelfAndConnectDuringEmit) {
    Signal<i32> sig;
    gSignal = &sig;
    gSelfId = sig.connectRaw(&disconnectSelf);
    gLateCalls = 0;
    (void)sig.connectRaw(&connectDuringEmit);

    sig.emit(1);
    CYSIGYR_CHECK(gLateCalls == 0); // slots connected during an emit run from the next emit on
    CYSIGYR_CHECK(sig.listenerCount() == 2); // connectDuringEmit + lateSlot (self removed)

    sig.emit(2);
    CYSIGYR_CHECK(gLateCalls == 1);
    gSignal = nullptr;
}

// ---------------------------------------------------------------------------------------------------
// 1.2 C ABI: several string arguments in one callback
// ---------------------------------------------------------------------------------------------------

namespace {
std::string gArg0;
std::string gArg1;
void cChatCallback(void*, const cysigyr_variant_t* args, size_t count) {
    if (count == 2) {
        gArg0.assign(args[0].value.str.data, args[0].value.str.length);
        gArg1.assign(args[1].value.str.data, args[1].value.str.length);
    }
}
} // namespace

CYSIGYR_TEST(Audit_1_2_CAbiSignalWithTwoStrings) {
    AuditChat chat;
    cysigyr_connection_id_t cid = 0;
    const cysigyr_status_t st =
        cysigyr_connect_signal(cysigyr_global_registry(), cysigyr_type_id_from_name("audit.Chat"), &chat, "onMessage",
                               &cChatCallback, nullptr, 0, &cid);
    CYSIGYR_REQUIRE(st == CYSIGYR_OK);
    chat.onMessage.emit(std::string("alice"), std::string("a message longer than the inline buffer"));
    CYSIGYR_CHECK(gArg0 == "alice");
    CYSIGYR_CHECK(gArg1 == "a message longer than the inline buffer");
}

// ---------------------------------------------------------------------------------------------------
// 1.3 Static registrar must not unregister a type owned by another module
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_1_3_RegistrarDoesNotRemoveForeignType) {
    TypeRegistry& reg = TypeRegistry::global();
    const ModuleId owner = ModuleId::fromName("audit.owner");
    {
        ModuleRegistrationScope scope(reg, owner, /*autoUnregister=*/true);
        CYSIGYR_REQUIRE(
            scope.reflect<AuditVictim>("audit.Victim", [](TypeBuilder<AuditVictim>& t) { t.field<&AuditVictim::x>("x"); })
                .ok());
        const usize failuresBefore = reg.staticRegistrationFailures().size();
        {
            // Constructed while a global registry is installed (a module loaded at run time): applied at once, and
            // refused because another module owns the name. The refusal is kept in the declaration.
            detail::StaticTypeRegistrar<AuditVictim> stale(ModuleId::fromName("audit.stale"), "audit.Victim", nullptr);
            CYSIGYR_CHECK(stale.registeredIn == nullptr);
            CYSIGYR_CHECK(stale.refusedBy == &reg);
            CYSIGYR_CHECK(reg.staticRegistrationFailures().size() == failuresBefore + 1);
        }
        CYSIGYR_CHECK(reg.findType("audit.Victim") != nullptr);
        CYSIGYR_CHECK(reg.staticRegistrationFailures().size() == failuresBefore); // gone with its declaration

        // Owner-checked removal refuses a non-owner and accepts the owner.
        CYSIGYR_CHECK(!reg.unregisterType(TypeId::of<AuditVictim>(), ModuleId::fromName("audit.stale")));
        CYSIGYR_CHECK(reg.findType("audit.Victim") != nullptr);
    }
    CYSIGYR_CHECK(reg.findType("audit.Victim") == nullptr);
}

// ---------------------------------------------------------------------------------------------------
// 1.4 Owner type checks on direct FieldMeta / MethodMeta use
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_1_4_OwnerTypeChecks) {
    const TypeMeta* ranged = TypeRegistry::global().findType("audit.Ranged");
    CYSIGYR_REQUIRE(ranged != nullptr);
    AuditOther other{};
    AuditRanged good{};

    const FieldMeta* value = ranged->findField("value");
    CYSIGYR_REQUIRE(value != nullptr);
    CYSIGYR_CHECK(value->get(AnyView::from(other)).failed());
    CYSIGYR_CHECK(value->set(AnyMutView::from(other), Variant(1.0f)).failed());
    CYSIGYR_CHECK(other.x == 7);
    CYSIGYR_CHECK(value->get(AnyView::from(good)).ok());

    const MethodMeta* add = ranged->findMethod("add");
    CYSIGYR_REQUIRE(add != nullptr);
    const Variant arg(i32{3});
    CYSIGYR_CHECK(add->invoke(AnyMutView::from(other), cysokl::Span<const Variant>(&arg, 1)).failed());
    auto r = add->invoke(AnyMutView::from(good), cysokl::Span<const Variant>(&arg, 1));
    CYSIGYR_REQUIRE(r.ok());
    CYSIGYR_CHECK(r.value().tryGet<i32>() == 8);
}

// ---------------------------------------------------------------------------------------------------
// 1.5 OwnedString views must not claim to be std::string
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_1_5_OwnedStringViewIsNotStdString) {
    Variant v = Variant::fromOwnedString("short");
    CYSIGYR_CHECK(!v.asAnyMutView().is<std::string>());
    CYSIGYR_CHECK(!v.asAnyView().is<std::string>());
    CYSIGYR_CHECK(v.tryGet<std::string>().has_value());
}

// ---------------------------------------------------------------------------------------------------
// 1.6 Locale-independent schema JSON, non-finite numbers
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_1_6_SchemaJsonIgnoresLocale) {
    const std::string reference = SchemaExporter::exportJson(TypeRegistry::global());
    const char* commaLocales[] = {"French_France.1252", "fr_FR.UTF-8", "de_DE.UTF-8"};
    bool switched = false;
    for (const char* name : commaLocales) {
        if (std::setlocale(LC_ALL, name) != nullptr) {
            switched = true;
            break;
        }
    }
    const std::string localized = SchemaExporter::exportJson(TypeRegistry::global());
    std::setlocale(LC_ALL, "C");
#if CYSIGYR_WITH_EDITOR_META
    CYSIGYR_CHECK(localized.find("0,5") == std::string::npos);
    CYSIGYR_CHECK(localized.find("0.5") != std::string::npos);
#endif
    CYSIGYR_CHECK(localized == reference);
    (void)switched;
}

CYSIGYR_TEST(Audit_O_SchemaHashSameForPrettyAndCompact) {
    SchemaExportOptions pretty{};
    SchemaExportOptions compact{};
    compact.prettyPrint = false;
    const std::string a = SchemaExporter::exportJson(TypeRegistry::global(), pretty);
    const std::string b = SchemaExporter::exportJson(TypeRegistry::global(), compact);
    const u64 expected = SchemaExporter::computeSchemaHash(TypeRegistry::global());
    char hex[32];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(expected));
    CYSIGYR_CHECK(a.find(hex) != std::string::npos);
    CYSIGYR_CHECK(b.find(hex) != std::string::npos);
    CYSIGYR_CHECK(b.find('\n') == std::string::npos);
}

// ---------------------------------------------------------------------------------------------------
// 1.7 Fields declared in a non-virtual base class
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_1_7_BaseClassField) {
    AuditDerived d{};
    d.hp = 77;
    auto r = TypeRegistry::global().getField(AnyView::from(d), "hp");
    CYSIGYR_REQUIRE(r.ok());
    CYSIGYR_CHECK(r.value().tryGet<i32>() == 77);
    CYSIGYR_CHECK(TypeRegistry::global().setField(AnyMutView::from(d), "hp", Variant(i32{5})).ok());
    CYSIGYR_CHECK(d.hp == 5);
}

// ---------------------------------------------------------------------------------------------------
// 1.8 Variant construction from pointers / non-fixed-width integers
// ---------------------------------------------------------------------------------------------------

static_assert(!std::is_constructible_v<Variant, int*>, "Variant(T*) must not silently become a bool");
static_assert(!std::is_constructible_v<Variant, int AuditOther::*>);
static_assert(std::is_constructible_v<Variant, const char*>);
static_assert(!std::is_convertible_v<u32, FieldId>, "FieldId(u32) is explicit");

CYSIGYR_TEST(Audit_1_8_VariantIntegers) {
    const long long ll = -7;
    const Variant a = ll;
    CYSIGYR_CHECK(a.kind() == VariantKind::I64);
    CYSIGYR_CHECK(a.tryGet<long long>() == -7);

    const unsigned long ul = 9;
    const Variant b = ul;
    CYSIGYR_CHECK(b.tryGet<unsigned long>() == 9u);
    CYSIGYR_CHECK(TypeId::of<long long>() == TypeId::of<i64>());

    char text[] = "mutable";
    const Variant c = text;
    CYSIGYR_CHECK(c.kind() != VariantKind::Bool);
}

// ---------------------------------------------------------------------------------------------------
// O3: one prototype per registered type
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_O_SinglePrototypePerType) { CYSIGYR_CHECK(AuditCounted::constructions == 1); }

// ---------------------------------------------------------------------------------------------------
// 2.2 Listeners notified when a single type is unregistered
// ---------------------------------------------------------------------------------------------------

namespace {
struct RecordingListener final : IModuleLifecycleListener {
    std::vector<TypeId> removedTypes;
    int moduleCalls = 0;
    void onModuleUnregistered(ModuleId) noexcept override { ++moduleCalls; }
    void onTypeUnregistered(TypeId id, ModuleId) noexcept override { removedTypes.push_back(id); }
};
} // namespace

CYSIGYR_TEST(Audit_2_2_ListenerNotifiedOnUnregisterType) {
    TypeRegistry reg;
    RecordingListener listener;
    reg.addModuleListener(&listener);
    const ModuleId mod = ModuleId::fromName("audit.listener");
    {
        ModuleRegistrationScope scope(reg, mod, /*autoUnregister=*/false);
        CYSIGYR_REQUIRE(scope.reflect<AuditVictim>("audit.Victim", [](TypeBuilder<AuditVictim>&) {}).ok());
    }
    CYSIGYR_CHECK(reg.unregisterType(TypeId::of<AuditVictim>()));
    CYSIGYR_CHECK(listener.removedTypes.size() == 1);
    reg.removeModuleListener(&listener);
}

// ---------------------------------------------------------------------------------------------------
// 2.1 Lookup results keep metadata alive
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_2_1_LookupKeepsMetadataAlive) {
    TypeRegistry reg;
    const ModuleId mod = ModuleId::fromName("audit.lifetime");
    {
        ModuleRegistrationScope scope(reg, mod, /*autoUnregister=*/false);
        CYSIGYR_REQUIRE(scope
                            .reflect<AuditOther>("audit.Other",
                                                 [](TypeBuilder<AuditOther>& t) { t.field<&AuditOther::x>("x"); })
                            .ok());
    }
    const FieldLookupResult found = reg.findFieldRecursive(TypeId::of<AuditOther>(), "x");
    CYSIGYR_REQUIRE(found.field != nullptr);
    CYSIGYR_CHECK(reg.unregisterModule(mod) == 1);
    // The metadata is gone from the registry but the lookup result still owns it.
    CYSIGYR_CHECK(found.declaringType != nullptr);
    CYSIGYR_CHECK(found.field->name == "x");
}

// ---------------------------------------------------------------------------------------------------
// Invoke / field access by id
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_O_InvokeAndFieldById) {
    TypeRegistry& reg = TypeRegistry::global();
    AuditRanged r{};
    const MethodLookupResult m = reg.findMethodRecursive(TypeId::of<AuditRanged>(), "add");
    CYSIGYR_REQUIRE(m.method != nullptr);
    const Variant arg(i32{1});
    auto res = reg.invoke(AnyMutView::from(r), m.method->id, cysokl::Span<const Variant>(&arg, 1));
    CYSIGYR_REQUIRE(res.ok());
    CYSIGYR_CHECK(res.value().tryGet<i32>() == 6);

    const FieldLookupResult f = reg.findFieldRecursive(TypeId::of<AuditRanged>(), "value");
    CYSIGYR_REQUIRE(f.field != nullptr);
    CYSIGYR_CHECK(reg.setField(AnyMutView::from(r), f.field->id, Variant(2.0f)).ok());
    CYSIGYR_CHECK(r.value == 2.0f);
}

// ---------------------------------------------------------------------------------------------------
// 2.3 ScriptHost: runtimes may call back into the host without deadlocking
// ---------------------------------------------------------------------------------------------------

namespace {
class ReentrantRuntime final : public IScriptRuntime {
public:
    ScriptHost* host = nullptr;
    int ticks = 0;
    usize seenRuntimes = 0;

    std::string_view runtimeName() const noexcept override { return "audit-reentrant"; }
    std::string_view fileExtension() const noexcept override { return ".audit"; }
    ScriptRuntimeCapabilities capabilities() const noexcept override { return ScriptRuntimeCapabilities::None; }
    cysokl::Status initialize(TypeRegistry&) override { return cysokl::Status::success(); }
    void shutdown() noexcept override {}
    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest&) override { return ScriptModuleHandle(1); }
    cysokl::Status hotReloadScript(ScriptModuleHandle, const ScriptLoadRequest&) override {
        return cysokl::Status::success();
    }
    cysokl::Status unloadScript(ScriptModuleHandle) override { return cysokl::Status::success(); }
    void tick(f32) override {
        ++ticks;
        // Each of these takes the host's locks: they used to deadlock when called from a runtime callback.
        seenRuntimes = host->runtimeCount();
        (void)host->runtimeNames();
        host->setLimits(ScriptLimits{});
        (void)host->aggregatedStats();
    }
    cysokl::Result<Variant> invokeExport(ScriptModuleHandle, std::string_view, cysokl::Span<const Variant>) override {
        return Variant(i32{host->runtimeCount() > 0 ? 1 : 0});
    }
    void setLimits(const ScriptLimits&) noexcept override {}
    void setDebugHook(IScriptDebugHook*) noexcept override {}
    void onModuleUnregistered(ModuleId) noexcept override {}
    ScriptRuntimeStats stats() const noexcept override { return {}; }
};
} // namespace

CYSIGYR_TEST(Audit_2_3_ScriptHostReentrancy) {
    TypeRegistry reg;
    ScriptHost host;
    CYSIGYR_REQUIRE(host.initialize(reg).ok());
    auto runtime = std::make_unique<ReentrantRuntime>();
    ReentrantRuntime* rt = runtime.get();
    rt->host = &host;
    CYSIGYR_REQUIRE(host.registerRuntime(std::move(runtime)).ok());

    host.tick(0.016f);
    CYSIGYR_CHECK(rt->ticks == 1);
    CYSIGYR_CHECK(rt->seenRuntimes == 1);

    ScriptLoadRequest req{};
    req.virtualPath = "test.audit";
    auto handle = host.loadScript("audit-reentrant", req);
    CYSIGYR_REQUIRE(handle.ok());
    auto out = host.invokeExport(handle.value(), "main", {});
    CYSIGYR_REQUIRE(out.ok());
    CYSIGYR_CHECK(out.value().tryGet<i32>() == 1);

    const auto names = host.runtimeNames();
    CYSIGYR_CHECK(names.size() == 1 && names[0] == "audit-reentrant");
    host.shutdown();
}

// ---------------------------------------------------------------------------------------------------
// 2.10 Schema diff completeness
// ---------------------------------------------------------------------------------------------------

namespace {
SchemaSnapshot makeSnapshot() {
    SchemaSnapshot s{};
    SchemaTypeSnapshot t{};
    t.canonicalName = "audit.Diff";
    t.id = TypeId::fromName(t.canonicalName);
    t.size = 8;
    t.alignment = 4;
    t.fields.push_back(SchemaFieldSnapshot{"hp", FieldId(1), TypeId::of<i32>(), FieldFlags::EditAnywhere, 4});
    SchemaMethodSnapshot m{};
    m.name = "run";
    m.id = MethodId::fromName("run");
    m.flags = MethodFlags::ScriptCallable;
    t.methods.push_back(m);
    s.types.push_back(t);
    SchemaEnumSnapshot e{};
    e.canonicalName = "audit.DiffEnum";
    e.entries.emplace_back("A", 0);
    s.enums.push_back(e);
    return s;
}
} // namespace

CYSIGYR_TEST(Audit_2_10_SchemaDiffCompleteness) {
    const SchemaSnapshot base = makeSnapshot();
    CYSIGYR_CHECK(SchemaExporter::diff(base, base).isEmpty());

    SchemaSnapshot sized = base;
    sized.types[0].size = 12;
    CYSIGYR_CHECK(SchemaExporter::diff(base, sized).hasBreakingChanges());

    SchemaSnapshot readOnly = base;
    readOnly.types[0].fields[0].flags = FieldFlags::EditAnywhere | FieldFlags::ReadOnly;
    CYSIGYR_CHECK(SchemaExporter::diff(base, readOnly).hasBreakingChanges());

    SchemaSnapshot cosmetic = base;
    cosmetic.types[0].fields[0].flags = FieldFlags::EditAnywhere | FieldFlags::Deprecated;
    const SchemaDiff cosmeticDiff = SchemaExporter::diff(base, cosmetic);
    CYSIGYR_CHECK(!cosmeticDiff.isEmpty());
    CYSIGYR_CHECK(!cosmeticDiff.hasBreakingChanges());

    SchemaSnapshot fieldSize = base;
    fieldSize.types[0].fields[0].size = 8;
    CYSIGYR_CHECK(SchemaExporter::diff(base, fieldSize).hasBreakingChanges());

    SchemaSnapshot madeStatic = base;
    madeStatic.types[0].methods[0].flags = MethodFlags::ScriptCallable | MethodFlags::Static;
    CYSIGYR_CHECK(SchemaExporter::diff(base, madeStatic).hasBreakingChanges());

    SchemaSnapshot rebased = base;
    rebased.types[0].baseTypeIds.push_back(TypeId::fromName("audit.SomeBase"));
    CYSIGYR_CHECK(SchemaExporter::diff(base, rebased).hasBreakingChanges());

    SchemaSnapshot flagsEnum = base;
    flagsEnum.enums[0].isBitFlags = true;
    CYSIGYR_CHECK(SchemaExporter::diff(base, flagsEnum).hasBreakingChanges());
}

// ---------------------------------------------------------------------------------------------------
// 2.8 C ABI: exception safety / new variant kinds
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_2_8_CAbiNewKindsRoundTrip) {
    static_assert(sizeof(cysigyr_variant_t{}.kind) == 4);
    AuditRanged r{};
    cysigyr_variant_t out{};
    const cysigyr_status_t st = cysigyr_get_field(cysigyr_global_registry(), cysigyr_type_id_from_name("audit.Ranged"),
                                                  &r, "value", &out);
    CYSIGYR_REQUIRE(st == CYSIGYR_OK);
    CYSIGYR_CHECK(out.kind == CYSIGYR_VARIANT_F32);
    CYSIGYR_CHECK(out.value.f32 == 0.5f);
}

// ---------------------------------------------------------------------------------------------------
// O2: flattened member index (hiding, multiple inheritance, invalidation, concurrency)
// ---------------------------------------------------------------------------------------------------

namespace {

struct FlatA {
    i32 a = 1;
    i32 shared = 10;
    i32 getA() const { return a; }
};
struct FlatB {
    i32 b = 2;
    i32 shared = 20;
};
struct FlatC : FlatA, FlatB {
    i32 c = 3;
    i32 shared = 30; // hides FlatA::shared and FlatB::shared
};

void reflectA(TypeBuilder<FlatA>& t) {
    t.field<&FlatA::a>("a");
    t.field<&FlatA::shared>("shared");
    t.method<&FlatA::getA>("getA");
}
void reflectB(TypeBuilder<FlatB>& t) {
    t.field<&FlatB::b>("b");
    t.field<&FlatB::shared>("shared");
}
void reflectC(TypeBuilder<FlatC>& t) {
    t.base<FlatA>();
    t.base<FlatB>();
    t.field<&FlatC::c>("c");
    t.field<&FlatC::shared>("shared");
}

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(FlatA, "audit.FlatA");
CYSIGYR_DECLARE_TYPE_NAME(FlatB, "audit.FlatB");
CYSIGYR_DECLARE_TYPE_NAME(FlatC, "audit.FlatC");

CYSIGYR_TEST(Audit_O2_FlatIndexHidingAndMultipleInheritance) {
    TypeRegistry reg;
    ModuleRegistrationScope scope(reg, ModuleId::fromName("audit.flat"), /*autoUnregister=*/true);
    CYSIGYR_REQUIRE(scope.reflect<FlatA>("audit.FlatA", &reflectA).ok());
    CYSIGYR_REQUIRE(scope.reflect<FlatB>("audit.FlatB", &reflectB).ok());
    CYSIGYR_REQUIRE(scope.reflect<FlatC>("audit.FlatC", &reflectC).ok());

    FlatC obj{};
    obj.FlatA::a = 11;
    obj.FlatB::b = 22;
    const AnyView view = AnyView::from(obj);

    CYSIGYR_CHECK(reg.getField(view, "a").value().tryGet<i32>() == 11);
    CYSIGYR_CHECK(reg.getField(view, "b").value().tryGet<i32>() == 22); // second base: non-zero offset
    CYSIGYR_CHECK(reg.getField(view, "shared").value().tryGet<i32>() == 30); // derived member hides bases
    CYSIGYR_CHECK(reg.getField(view, FieldId::fromName("b")).value().tryGet<i32>() == 22);
    CYSIGYR_CHECK(reg.getField(view, "missing").failed());

    const FieldLookupResult bLookup = reg.findFieldRecursive(TypeId::of<FlatC>(), "b");
    CYSIGYR_REQUIRE(bLookup.field != nullptr);
    CYSIGYR_CHECK(bLookup.declaringTypeId == TypeId::of<FlatB>());
    const auto expectedB = reinterpret_cast<const char*>(static_cast<const FlatB*>(&obj)) -
                           reinterpret_cast<const char*>(&obj);
    CYSIGYR_CHECK(bLookup.baseOffset == static_cast<isize>(expectedB));

    isize offset = -1;
    CYSIGYR_CHECK(reg.computeBaseOffset(TypeId::of<FlatC>(), TypeId::of<FlatB>(), offset));
    CYSIGYR_CHECK(offset == static_cast<isize>(expectedB));
    CYSIGYR_CHECK(reg.isDerivedFrom(TypeId::of<FlatC>(), TypeId::of<FlatA>()));
    CYSIGYR_CHECK(!reg.isDerivedFrom(TypeId::of<FlatA>(), TypeId::of<FlatC>()));

    auto r = reg.invokeConst(view, "getA");
    CYSIGYR_REQUIRE(r.ok());
    CYSIGYR_CHECK(r.value().tryGet<i32>() == 11);
}

CYSIGYR_TEST(Audit_O2_FlatIndexInvalidation) {
    TypeRegistry reg;
    const ModuleId derivedMod = ModuleId::fromName("audit.flat.derived");
    const ModuleId baseMod = ModuleId::fromName("audit.flat.base");
    ModuleRegistrationScope derivedScope(reg, derivedMod, /*autoUnregister=*/true);
    // Derived registered first, while its bases are unknown: inherited members are not resolvable yet.
    CYSIGYR_REQUIRE(derivedScope.reflect<FlatC>("audit.FlatC", &reflectC).ok());
    FlatC obj{};
    const AnyView view = AnyView::from(obj);
    CYSIGYR_CHECK(reg.getField(view, "c").ok()); // builds and caches the index
    CYSIGYR_CHECK(reg.getField(view, "a").failed());
    isize offset = -1;
    CYSIGYR_CHECK(reg.computeBaseOffset(TypeId::of<FlatC>(), TypeId::of<FlatA>(), offset)); // declared base

    {
        ModuleRegistrationScope baseScope(reg, baseMod, /*autoUnregister=*/true);
        CYSIGYR_REQUIRE(baseScope.reflect<FlatA>("audit.FlatA", &reflectA).ok());
        // Registering the base invalidates the cached index of the derived type.
        CYSIGYR_CHECK(reg.getField(view, "a").value().tryGet<i32>() == 1);
        CYSIGYR_CHECK(reg.getField(view, "shared").value().tryGet<i32>() == 30);
    }
    // Base module unloaded: the inherited member disappears again.
    CYSIGYR_CHECK(reg.getField(view, "a").failed());
    CYSIGYR_CHECK(reg.getField(view, "c").ok());
}

CYSIGYR_TEST(Audit_O2_FlatIndexConcurrentLookupsAndRegistration) {
    TypeRegistry reg;
    ModuleRegistrationScope scope(reg, ModuleId::fromName("audit.flat.mt"), /*autoUnregister=*/true);
    CYSIGYR_REQUIRE(scope.reflect<FlatA>("audit.FlatA", &reflectA).ok());
    CYSIGYR_REQUIRE(scope.reflect<FlatB>("audit.FlatB", &reflectB).ok());
    CYSIGYR_REQUIRE(scope.reflect<FlatC>("audit.FlatC", &reflectC).ok());

    std::atomic<bool> stop{false};
    std::atomic<int> errors{0};
    std::vector<std::thread> readers;
    for (int t = 0; t < 4; ++t) {
        readers.emplace_back([&]() {
            FlatC obj{};
            const AnyView view = AnyView::from(obj);
            while (!stop.load(std::memory_order_relaxed)) {
                auto r = reg.getField(view, "b");
                if (!r.ok() || r.value().tryGet<i32>() != 2) {
                    errors.fetch_add(1);
                }
            }
        });
    }
    // Writer: churn an unrelated type so the flat cache is invalidated and rebuilt continuously.
    const ModuleId churn = ModuleId::fromName("audit.flat.churn");
    for (int i = 0; i < 300; ++i) {
        ModuleRegistrationScope churnScope(reg, churn, /*autoUnregister=*/true);
        (void)churnScope.reflect<AuditOther>("audit.Other", [](TypeBuilder<AuditOther>& t) {
            t.field<&AuditOther::x>("x");
        });
    }
    stop.store(true);
    for (std::thread& th : readers) {
        th.join();
    }
    CYSIGYR_CHECK(errors.load() == 0);
}

// ---------------------------------------------------------------------------------------------------
// O6: registry generation and the C ABI two-step schema export (serialized once, never stale)
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(Audit_O6_RegistryGeneration) {
    TypeRegistry a;
    TypeRegistry b;
    CYSIGYR_CHECK(a.generation() == 0);
    ModuleRegistrationScope scopeA(a, ModuleId::fromName("audit.gen.a"), /*autoUnregister=*/false);
    CYSIGYR_REQUIRE(scopeA.reflect<FlatA>("audit.FlatA", &reflectA).ok());
    const u64 g1 = a.generation();
    CYSIGYR_CHECK(g1 != 0);
    CYSIGYR_CHECK(!scopeA.reflect<FlatA>("audit.FlatA", &reflectA).ok()); // duplicate: no change
    CYSIGYR_CHECK(a.generation() == g1);

    ModuleRegistrationScope scopeB(b, ModuleId::fromName("audit.gen.b"), /*autoUnregister=*/false);
    CYSIGYR_REQUIRE(scopeB.reflect<FlatA>("audit.FlatA", &reflectA).ok());
    CYSIGYR_CHECK(b.generation() != g1); // unique across registries

    CYSIGYR_CHECK(a.unregisterType(TypeId::of<FlatA>()));
    CYSIGYR_CHECK(a.generation() != g1);
    const u64 g2 = a.generation();
    CYSIGYR_CHECK(a.unregisterModule(ModuleId::fromName("audit.gen.none")) == 0);
    CYSIGYR_CHECK(a.generation() == g2); // nothing removed: no change
    b.clear();
    CYSIGYR_CHECK(b.generation() != g2);
}

CYSIGYR_TEST(Audit_O6_CAbiSchemaExportNeverStale) {
    TypeRegistry reg;
    ModuleRegistrationScope scope(reg, ModuleId::fromName("audit.schema.cache"), /*autoUnregister=*/false);
    CYSIGYR_REQUIRE(scope.reflect<FlatA>("audit.FlatA", &reflectA).ok());
    const auto* creg = reinterpret_cast<const cysigyr_registry_t*>(&reg);

    // Normal two-step use returns exactly what SchemaExporter produces.
    size_t required = 0;
    CYSIGYR_CHECK(cysigyr_export_schema_json(creg, nullptr, 0, &required) == CYSIGYR_ERR_BUFFER_TOO_SMALL);
    std::string buffer(required, '#');
    CYSIGYR_REQUIRE(cysigyr_export_schema_json(creg, buffer.data(), buffer.size(), &required) == CYSIGYR_OK);
    CYSIGYR_CHECK(std::string(buffer.c_str()) == SchemaExporter::exportJson(reg));

    // Size query, then the registry changes before the copy: the copy must reflect the new contents.
    size_t before = 0;
    (void)cysigyr_export_schema_json(creg, nullptr, 0, &before);
    CYSIGYR_REQUIRE(scope.reflect<FlatB>("audit.FlatB", &reflectB).ok());
    std::string stale(before, '#');
    size_t after = 0;
    CYSIGYR_CHECK(cysigyr_export_schema_json(creg, stale.data(), stale.size(), &after) ==
                  CYSIGYR_ERR_BUFFER_TOO_SMALL);
    CYSIGYR_CHECK(after > before);
    std::string fresh(after, '#');
    CYSIGYR_REQUIRE(cysigyr_export_schema_json(creg, fresh.data(), fresh.size(), &after) == CYSIGYR_OK);
    const std::string expected = SchemaExporter::exportJson(reg);
    CYSIGYR_CHECK(std::string(fresh.c_str()) == expected);
    CYSIGYR_CHECK(expected.find("audit.FlatB") != std::string::npos);

    // Another registry at the same thread never reuses this one's cache.
    TypeRegistry other;
    const auto* cother = reinterpret_cast<const cysigyr_registry_t*>(&other);
    size_t otherSize = 0;
    (void)cysigyr_export_schema_json(creg, nullptr, 0, &required);
    (void)cysigyr_export_schema_json(cother, nullptr, 0, &otherSize);
    CYSIGYR_CHECK(otherSize == SchemaExporter::exportJson(other).size() + 1);
}

int main() {
    // The host owns the global registry: installed here, with every CYSIGYR_REFLECT declaration registered,
    // and destroyed (nothing left allocated) when main returns.
    const cysigyr::GlobalRegistryScope registry;
    return cysigyr::test::runAll("CySigyr.AuditRegression");
}
