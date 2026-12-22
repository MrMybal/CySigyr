// CySigyr - SchemaAndCAbiRegression.cpp
// Jalon 2 validation:
//   - Deterministic .cysigyr.json export (registration-order independent, identical schemaHash)
//   - SchemaExporter::diff (non-breaking additions vs breaking removals/type changes)
//   - Pure C11 ABI validation via CAbiPureCTest.c
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"
#include "cysigyr/Macros.h"
#include "cysigyr/c_api/cysigyr_c.h"
#include "cysigyr/c_api/cysigyr_script_c.h"

#include <memory>
#include <string>

extern "C" int cysigyr_run_pure_c11_cabi_tests(void);

using namespace cysigyr;

namespace {

enum class CabiMode : i32 {
    Inactive = 0,
    Active = 1,
};

struct CabiHealth {
    f32 hp = 100.0f;
    std::string tag = "player_health_component_long_tag_string";
    Signal<f32, f32> onDamaged;

    f32 takeDamage(f32 amount) {
        hp -= amount;
        onDamaged.emit(amount, hp);
        return hp;
    }

    static i64 addNumbers(i64 a, i64 b) noexcept { return a + b; }

    // 0.2 callables through the C ABI.
    static i64 applyTwice(ScriptFunction<i64(i64)> fn, i64 value) {
        return fn(fn(value).valueOr(-1000)).valueOr(-1000);
    }
    static ScriptFunction<i64(i64)> makeAdder() { return [](i64 v) { return v + 10; }; }
};

struct SchemaTypeA {
    i32 x = 1;
    f32 y = 2.0f;
};

struct SchemaTypeB {
    bool enabled = true;
};

struct SchemaTypeAV2 {
    i32 x = 1;
    f64 y = 2.0; // breaking: f32 -> f64!
    i32 addedField = 9;
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(SchemaTypeA, "schema.Alpha");
CYSIGYR_DECLARE_TYPE_NAME(SchemaTypeB, "schema.Beta");
CYSIGYR_DECLARE_TYPE_NAME(SchemaTypeAV2, "schema.Alpha");

CYSIGYR_REFLECT_ENUM(CabiMode, "cabi.Mode") {
    enumType.value("Inactive", CabiMode::Inactive).value("Active", CabiMode::Active);
}

CYSIGYR_REFLECT(CabiHealth, "cabi.Health") {
    type.flags(TypeFlags::Component | TypeFlags::Scriptable);
    type.field<&CabiHealth::hp>("hp", 1)
        .editor(CYSIGYR_EDITOR_META("Health", "Current HP", 0.0, 100.0))
        .flags(FieldFlags::EditAnywhere | FieldFlags::ScriptReadWrite);
    type.field<&CabiHealth::tag>("tag", 2).flags(FieldFlags::EditAnywhere);
    type.method<&CabiHealth::takeDamage>("takeDamage", {"amount"}).flags(MethodFlags::ScriptCallable);
    type.method<&CabiHealth::addNumbers>("addNumbers", {"a", "b"}).flags(MethodFlags::ScriptCallable);
    type.method<&CabiHealth::applyTwice>("applyTwice", {"fn", "value"}).flags(MethodFlags::ScriptCallable);
    type.method<&CabiHealth::makeAdder>("makeAdder").flags(MethodFlags::ScriptCallable);
    type.signal<&CabiHealth::onDamaged>("onDamaged", {"delta", "newHp"}).flags(SignalFlags::ScriptBindable);
}

CYSIGYR_TEST(DeterministicSchemaExportRegardlessOfOrder) {
    TypeRegistry reg1;
    TypeRegistry reg2;
    const ModuleId mod = ModuleId::fromName("schema.test");

    {
        ModuleRegistrationScope s1(reg1, mod, false);
        CYSIGYR_REQUIRE(s1.reflect<SchemaTypeA>("schema.Alpha", [](auto& t) {
            t.template field<&SchemaTypeA::x>("x", 1);
            t.template field<&SchemaTypeA::y>("y", 2);
        }).ok());
        CYSIGYR_REQUIRE(s1.reflect<SchemaTypeB>("schema.Beta", [](auto& t) {
            t.template field<&SchemaTypeB::enabled>("enabled", 1);
        }).ok());
    }

    // Register in REVERSE order in reg2!
    {
        ModuleRegistrationScope s2(reg2, mod, false);
        CYSIGYR_REQUIRE(s2.reflect<SchemaTypeB>("schema.Beta", [](auto& t) {
            t.template field<&SchemaTypeB::enabled>("enabled", 1);
        }).ok());
        CYSIGYR_REQUIRE(s2.reflect<SchemaTypeA>("schema.Alpha", [](auto& t) {
            t.template field<&SchemaTypeA::x>("x", 1);
            t.template field<&SchemaTypeA::y>("y", 2);
        }).ok());
    }

    const std::string json1 = SchemaExporter::exportJson(reg1);
    const std::string json2 = SchemaExporter::exportJson(reg2);
    CYSIGYR_CHECK(json1 == json2);
    CYSIGYR_CHECK(SchemaExporter::computeSchemaHash(reg1) == SchemaExporter::computeSchemaHash(reg2));
    CYSIGYR_CHECK(json1.find("\"schemaVersion\": \"1.0\"") != std::string::npos);
    CYSIGYR_CHECK(json1.find("\"schema.Alpha\"") != std::string::npos);
    CYSIGYR_CHECK(json1.find("\"schema.Beta\"") != std::string::npos);
}

CYSIGYR_TEST(SchemaDiffDetectsAdditionsAndBreakingChanges) {
    TypeRegistry regBefore;
    TypeRegistry regAfter;
    const ModuleId mod = ModuleId::fromName("schema.diff");

    {
        ModuleRegistrationScope s(regBefore, mod, false);
        CYSIGYR_REQUIRE(s.reflect<SchemaTypeA>("schema.Alpha", [](auto& t) {
            t.template field<&SchemaTypeA::x>("x", 1);
            t.template field<&SchemaTypeA::y>("y", 2);
        }).ok());
    }

    const SchemaSnapshot snapBefore = SchemaExporter::captureSnapshot(regBefore);
    const SchemaDiff emptyDiff = SchemaExporter::diff(snapBefore, snapBefore);
    CYSIGYR_CHECK(emptyDiff.isEmpty());
    CYSIGYR_CHECK(!emptyDiff.hasBreakingChanges());

    // After: Alpha.y changed type f32 -> f64 (breaking!), Alpha.addedField added (non-breaking), Beta added (non-breaking)
    {
        ModuleRegistrationScope s(regAfter, mod, false);
        CYSIGYR_REQUIRE(s.reflect<SchemaTypeAV2>("schema.Alpha", [](auto& t) {
            t.template field<&SchemaTypeAV2::x>("x", 1);
            t.template field<&SchemaTypeAV2::y>("y", 2);
            t.template field<&SchemaTypeAV2::addedField>("addedField", 3);
        }).ok());
        CYSIGYR_REQUIRE(s.reflect<SchemaTypeB>("schema.Beta", [](auto& t) {
            t.template field<&SchemaTypeB::enabled>("enabled", 1);
        }).ok());
    }

    const SchemaSnapshot snapAfter = SchemaExporter::captureSnapshot(regAfter);
    const SchemaDiff diff = SchemaExporter::diff(snapBefore, snapAfter);
    CYSIGYR_CHECK(!diff.isEmpty());
    CYSIGYR_CHECK(diff.hasBreakingChanges());
    const std::string diffJson = diff.toJson();
    CYSIGYR_CHECK(diffJson.find("\"hasBreakingChanges\": true") != std::string::npos);
    CYSIGYR_CHECK(diffJson.find("type:schema.Alpha.field:y") != std::string::npos);
    CYSIGYR_CHECK(diffJson.find("type:schema.Alpha.field:addedField") != std::string::npos);
    CYSIGYR_CHECK(diffJson.find("type:schema.Beta") != std::string::npos);
}

CYSIGYR_TEST(PureC11CAbiSuite) {
    const int rc = cysigyr_run_pure_c11_cabi_tests();
    CYSIGYR_CHECK(rc == 0);
}

// The C ABI goes through the installed registry only: no hidden registry behind cysigyr_global_registry().
CYSIGYR_TEST(CAbiGlobalRegistryLifecycle) {
    TypeRegistry* const installed = TypeRegistry::installedGlobal();
    CYSIGYR_REQUIRE(installed != nullptr);
    CYSIGYR_CHECK(cysigyr_global_registry() == reinterpret_cast<cysigyr_registry_t*>(installed));

    cysigyr_install_global_registry(nullptr);
    CYSIGYR_CHECK(cysigyr_global_registry() == nullptr);

    cysigyr_registry_t* own = cysigyr_registry_create();
    CYSIGYR_REQUIRE(own != nullptr);
    cysigyr_install_global_registry(own);
    CYSIGYR_CHECK(cysigyr_global_registry() == own);
    // Every declaration is already held by the registry main() installed: nothing left to take.
    CYSIGYR_CHECK(cysigyr_registry_register_static_declarations(own) == 0);
    CYSIGYR_CHECK(cysigyr_registry_type_count(own) == 0);
    cysigyr_registry_destroy(own); // also uninstalls it
    CYSIGYR_CHECK(cysigyr_global_registry() == nullptr);

    TypeRegistry::installGlobal(installed);
    CYSIGYR_CHECK(cysigyr_registry_find_type_by_name(cysigyr_global_registry(), "cabi.Health") != nullptr);
}

// Per-thread buffers can be released (the host does it when it stops): a pending two-step schema export is simply
// recomputed afterwards.
CYSIGYR_TEST(CAbiThreadBuffersRelease) {
    const cysigyr_registry_t* reg = cysigyr_global_registry();
    size_t required = 0;
    CYSIGYR_CHECK(cysigyr_export_schema_json(reg, nullptr, 0, &required) == CYSIGYR_ERR_BUFFER_TOO_SMALL);
    CYSIGYR_REQUIRE(required > 1);
    cysigyr_release_thread_buffers();
    cysigyr_release_thread_buffers(); // twice: harmless
    std::string buffer(required, ' ');
    size_t again = 0;
    CYSIGYR_CHECK(cysigyr_export_schema_json(reg, buffer.data(), buffer.size(), &again) == CYSIGYR_OK);
    CYSIGYR_CHECK(again == required);
    CYSIGYR_CHECK(buffer.rfind("{", 0) == 0);
}

namespace {

/// Minimal runtime without execution contexts, driven through the C ABI.
class CabiRuntime final : public IScriptRuntime {
public:
    std::string_view runtimeName() const noexcept override { return "cabi-mock"; }
    std::string_view fileExtension() const noexcept override { return ".cabi"; }
    ScriptRuntimeCapabilities capabilities() const noexcept override { return ScriptRuntimeCapabilities::HotReload; }
    cysokl::Status initialize(TypeRegistry&) override { return cysokl::Status::success(); }
    void shutdown() noexcept override {}
    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest& request) override {
        lastPayload = std::string(cysokl::toStringView(request.payload));
        return ScriptModuleHandle(++loads);
    }
    cysokl::Status hotReloadScript(ScriptModuleHandle, const ScriptLoadRequest& request) override {
        lastPayload = std::string(cysokl::toStringView(request.payload));
        return cysokl::Status::success();
    }
    cysokl::Status unloadScript(ScriptModuleHandle) override { return cysokl::Status::success(); }
    void tick(f32 dt) override { ticked += dt; }
    cysokl::Result<Variant> invokeExport(ScriptModuleHandle, std::string_view name,
                                         cysokl::Span<const Variant> args) override {
        if (name == "budget") {
            return Variant(limits.maxInstructions);
        }
        if (name == "struct") {
            return Variant::fromValue(SchemaTypeA{});
        }
        if (name == "callback") {
            // Hands a callable back to C; the argument is added to its input.
            const i64 bias = args.size() > 0 ? args[0].extract<i64>().valueOr(0) : 0;
            auto made = makeScriptCallable([bias](cysokl::Span<const Variant> a) -> cysokl::Result<Variant> {
                return Variant(a[0].extract<i64>().valueOr(0) + bias);
            });
            if (made.failed()) {
                return made.status();
            }
            return Variant(std::move(made).value());
        }
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Unknown export");
    }
    void setLimits(const ScriptLimits& l) noexcept override { limits = l; }
    void setDebugHook(IScriptDebugHook*) noexcept override {}
    void onModuleUnregistered(ModuleId) noexcept override {}
    ScriptRuntimeStats stats() const noexcept override { return {}; }

    ScriptLimits limits{};
    std::string lastPayload;
    u64 loads = 0;
    f32 ticked = 0.0f;
};

} // namespace

// A C++ engine registers its runtimes, then hands the host to C (C#, Rust, ...).
CYSIGYR_TEST(CAbiScriptHostFromCpp) {
    ScriptHost host;
    CYSIGYR_REQUIRE(host.initialize(*TypeRegistry::installedGlobal()).ok());
    auto runtimePtr = std::make_unique<CabiRuntime>();
    CabiRuntime* runtime = runtimePtr.get();
    CYSIGYR_REQUIRE(host.registerRuntime(std::move(runtimePtr)).ok());

    cysigyr_script_host_t* c = cysigyr_script_host_from_cpp(host);
    CYSIGYR_CHECK(cysigyr_script_host_to_cpp(c) == &host);
    CYSIGYR_CHECK(cysigyr_script_host_is_initialized(c));
    CYSIGYR_CHECK(cysigyr_script_host_runtime_count(c) == 1);

    cysigyr_script_limits_t limits = cysigyr_script_limits_sandboxed();
    limits.max_instructions = 1234;
    CYSIGYR_CHECK(cysigyr_script_host_set_limits(c, &limits) == CYSIGYR_OK);
    CYSIGYR_CHECK(runtime->limits.maxInstructions == 1234);

    const char path[] = "game/main.cabi";
    const char payload[] = "v1";
    cysigyr_script_load_request_t request{};
    request.virtual_path = path;
    request.virtual_path_length = sizeof(path) - 1;
    request.payload = payload;
    request.payload_size = sizeof(payload) - 1;
    request.source_kind = CYSIGYR_SCRIPT_TEXT_SOURCE;

    // This runtime has no execution contexts: another context is refused.
    cysigyr_script_handle_t handle{};
    request.context = 3;
    CYSIGYR_CHECK(cysigyr_script_host_load(c, nullptr, &request, &handle) == CYSIGYR_ERR_NOT_SUPPORTED);
    request.context = CYSIGYR_SCRIPT_DEFAULT_CONTEXT;
    CYSIGYR_REQUIRE(cysigyr_script_host_load(c, nullptr, &request, &handle) == CYSIGYR_OK);
    CYSIGYR_CHECK(runtime->lastPayload == "v1");
    CYSIGYR_CHECK(cysigyr_script_host_load(c, "no-such-runtime", &request, &handle) == CYSIGYR_ERR_NOT_FOUND);

    cysigyr_variant_t result{};
    CYSIGYR_REQUIRE(cysigyr_script_host_invoke_export(c, handle, "budget", nullptr, 0, &result) == CYSIGYR_OK);
    CYSIGYR_CHECK(result.kind == CYSIGYR_VARIANT_U64 && result.value.u64 == 1234);
    CYSIGYR_CHECK(cysigyr_script_host_invoke_export(c, handle, "struct", nullptr, 0, &result) ==
                  CYSIGYR_ERR_NOT_SUPPORTED);
    CYSIGYR_CHECK(result.kind == CYSIGYR_VARIANT_VOID && result.type_id == cysigyr_type_id_from_name("schema.Alpha"));

    // A callable result is owned by the caller.
    cysigyr_variant_t bias{};
    bias.kind = CYSIGYR_VARIANT_I64;
    bias.value.i64 = 5;
    cysigyr_variant_t cb{};
    CYSIGYR_REQUIRE(cysigyr_script_host_invoke_export(c, handle, "callback", &bias, 1, &cb) == CYSIGYR_OK);
    CYSIGYR_REQUIRE(cb.kind == CYSIGYR_VARIANT_CALLABLE && cb.value.callable != nullptr);
    cysigyr_variant_t arg{};
    arg.kind = CYSIGYR_VARIANT_I64;
    arg.value.i64 = 37;
    cysigyr_variant_t sum{};
    CYSIGYR_CHECK(cysigyr_callable_call(cb.value.callable, &arg, 1, &sum) == CYSIGYR_OK);
    CYSIGYR_CHECK(sum.kind == CYSIGYR_VARIANT_I64 && sum.value.i64 == 42);
    cysigyr_variant_release(&cb);
    CYSIGYR_CHECK(cb.kind == CYSIGYR_VARIANT_VOID);

    const char payload2[] = "v2";
    request.payload = payload2;
    CYSIGYR_CHECK(cysigyr_script_host_hot_reload(c, handle, &request) == CYSIGYR_OK);
    CYSIGYR_CHECK(runtime->lastPayload == "v2");
    cysigyr_script_host_tick(c, 0.5f);
    CYSIGYR_CHECK(runtime->ticked == 0.5f);
    CYSIGYR_CHECK(cysigyr_script_host_unload(c, handle) == CYSIGYR_OK);
    host.shutdown();
}

// Audit of 2026-12-22, B9: a value C has no kind for was given as VOID, with a success code.
namespace {

struct CabiSmall { // fits in a Variant
    i32 a = 1;
    i32 b = 2;
};
struct CabiLarge { // boxed on the heap
    f64 values[5] = {1, 2, 3, 4, 5};
};

struct CabiStructs {
    CabiSmall small;
    CabiLarge large;
    Signal<CabiSmall, CabiLarge> onBoth;

    CabiLarge makeLarge() const { return large; }
    static CabiSmall makeSmall() { return CabiSmall{}; }
};

/// What a C callee received, read while it runs.
struct CabiSeen {
    int calls = 0;
    i64 sum = 0;

    void read(const cysigyr_variant_t& arg) {
        if (arg.kind != CYSIGYR_VARIANT_CONST_PTR || arg.value.const_ptr == nullptr) {
            return;
        }
        if (arg.type_id == TypeId::fromName("cabi.Small").value()) {
            sum += static_cast<const CabiSmall*>(arg.value.const_ptr)->b;
        } else if (arg.type_id == TypeId::fromName("cabi.Large").value()) {
            sum += static_cast<i64>(static_cast<const CabiLarge*>(arg.value.const_ptr)->values[4]);
        }
    }
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(CabiSmall, "cabi.Small");
CYSIGYR_DECLARE_TYPE_NAME(CabiLarge, "cabi.Large");
CYSIGYR_DECLARE_TYPE_NAME(CabiStructs, "cabi.Structs");

CYSIGYR_TEST(CAbiValuesWithoutACKind) {
    TypeRegistry registry;
    TypeBuilder<CabiStructs> type("cabi.Structs");
    type.field<&CabiStructs::small>("small");
    type.field<&CabiStructs::large>("large");
    type.method<&CabiStructs::makeLarge>("makeLarge");
    type.method<&CabiStructs::makeSmall>("makeSmall");
    type.signal<&CabiStructs::onBoth>("onBoth", {"small", "large"});
    CYSIGYR_REQUIRE(registry.registerType(std::move(type).build()).ok());
    const auto* reg = reinterpret_cast<const cysigyr_registry_t*>(&registry);
    const cysigyr_type_id_t structs = cysigyr_type_id_from_name("cabi.Structs");
    const cysigyr_type_id_t small = cysigyr_type_id_from_name("cabi.Small");
    const cysigyr_type_id_t large = cysigyr_type_id_from_name("cabi.Large");
    CabiStructs object;

    // A result: an error, with the TypeId of the value C cannot receive.
    cysigyr_variant_t out{};
    CYSIGYR_CHECK(cysigyr_get_field(reg, structs, &object, "small", &out) == CYSIGYR_ERR_NOT_SUPPORTED);
    CYSIGYR_CHECK(out.kind == CYSIGYR_VARIANT_VOID && out.type_id == small);
    CYSIGYR_CHECK(cysigyr_get_field(reg, structs, &object, "large", &out) == CYSIGYR_ERR_NOT_SUPPORTED);
    CYSIGYR_CHECK(out.kind == CYSIGYR_VARIANT_VOID && out.type_id == large);
    CYSIGYR_CHECK(cysigyr_invoke_method(reg, structs, &object, "makeLarge", nullptr, 0, &out) ==
                  CYSIGYR_ERR_NOT_SUPPORTED);
    CYSIGYR_CHECK(cysigyr_invoke_static(reg, structs, "makeSmall", nullptr, 0, &out) == CYSIGYR_ERR_NOT_SUPPORTED);
    CYSIGYR_CHECK(cysigyr_invoke_static(reg, structs, "makeSmall", nullptr, 0, nullptr) == CYSIGYR_OK); // not wanted
    ScriptCallable callable = ScriptFunction<CabiLarge()>([] { return CabiLarge{}; }).callable();
    CYSIGYR_CHECK(cysigyr_callable_call(reinterpret_cast<const cysigyr_callable_t*>(callable.rawBlock()), nullptr, 0,
                                        &out) == CYSIGYR_ERR_NOT_SUPPORTED);

    // An argument: a pointer to the value, which outlives the call.
    CabiSeen seen;
    cysigyr_connection_id_t connection = 0;
    CYSIGYR_REQUIRE(cysigyr_connect_signal(
                        reg, structs, &object, "onBoth",
                        [](void* user, const cysigyr_variant_t* args, size_t count) {
                            auto* s = static_cast<CabiSeen*>(user);
                            ++s->calls;
                            for (size_t i = 0; i < count; ++i) {
                                s->read(args[i]);
                            }
                        },
                        &seen, 0, &connection) == CYSIGYR_OK);
    object.onBoth.emit(CabiSmall{}, CabiLarge{});
    CYSIGYR_CHECK(seen.calls == 1 && seen.sum == 2 + 5);

    static constexpr cysigyr_callable_vtable_t kVtable{
        [](void* target, const cysigyr_variant_t* args, size_t count, cysigyr_variant_t* result) {
            auto* s = static_cast<CabiSeen*>(target);
            s->sum = 0;
            for (size_t i = 0; i < count; ++i) {
                s->read(args[i]);
            }
            result->kind = CYSIGYR_VARIANT_I64;
            result->value.i64 = s->sum;
            return CYSIGYR_OK;
        },
        nullptr};
    cysigyr_callable_t* cCallable = cysigyr_callable_create(&kVtable, &seen);
    const Variant values[] = {Variant::fromValue(CabiSmall{}), Variant::fromValue(CabiLarge{})};
    const auto called = ScriptCallable::borrow(reinterpret_cast<detail::ScriptCallableBlock*>(cCallable)).call(values);
    CYSIGYR_CHECK(called.ok() && called.value().tryGet<i64>() == 2 + 5);
    cysigyr_callable_release(cCallable);
}

// Audit of 2026-12-22, B1: a `T&` parameter is the object C points at, or the call is refused.
CYSIGYR_TEST(CAbiReferenceParameters) {
    struct Local {
        static void raise(CabiLarge& target, f64& total) {
            target.values[0] += 10.0;
            total = target.values[0];
        }
    };
    TypeRegistry registry;
    TypeBuilder<CabiStructs> type("cabi.Structs");
    type.method<&Local::raise>("raise", {"target", "total"});
    CYSIGYR_REQUIRE(registry.registerType(std::move(type).build()).ok());
    const auto* reg = reinterpret_cast<const cysigyr_registry_t*>(&registry);
    const cysigyr_type_id_t structs = cysigyr_type_id_from_name("cabi.Structs");
    CabiLarge target;
    double total = 0.0;
    cysigyr_variant_t args[2]{};
    args[0].kind = CYSIGYR_VARIANT_PTR;
    args[0].type_id = cysigyr_type_id_from_name("cabi.Large");
    args[0].value.ptr = &target;
    args[1].kind = CYSIGYR_VARIANT_PTR;
    args[1].type_id = cysigyr_type_id_from_name("f64");
    args[1].value.ptr = &total;
    CYSIGYR_CHECK(cysigyr_invoke_static(reg, structs, "raise", args, 2, nullptr) == CYSIGYR_OK);
    CYSIGYR_CHECK(target.values[0] == 11.0 && total == 11.0);

    args[1].kind = CYSIGYR_VARIANT_F64;
    args[1].value.f64 = 0.0;
    CYSIGYR_CHECK(cysigyr_invoke_static(reg, structs, "raise", args, 2, nullptr) == CYSIGYR_ERR_INVALID_ARG);
    CYSIGYR_CHECK(target.values[0] == 11.0);
}

int main() {
    // The host owns the global registry: installed here, with every CYSIGYR_REFLECT declaration registered,
    // and destroyed (nothing left allocated) when main returns.
    const cysigyr::GlobalRegistryScope registry;
    return cysigyr::test::runAll("CySigyr.SchemaAndCAbiRegression");
}
