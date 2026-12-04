// CySigyr - StrippedModesTest.cpp
// Jalon 2 proof of GRANULAR STRIPPING:
//   - Compiled with CYSIGYR_ENABLED=1, CYSIGYR_WITH_EDITOR_META=0,
//     CYSIGYR_WITH_SCRIPT_BINDINGS=0, CYSIGYR_WITH_SERIALIZATION_META=0
//   - Proves via C++20 concepts / static_assert that:
//     1) EditorMeta / AttributeSet members are physically stripped from FieldMeta / TypeMeta / EnumMeta
//     2) SerializationMeta is physically stripped from FieldMeta
//     3) MethodMeta / SignalMeta vectors are physically stripped from TypeMeta
//     4) type.method<...>() instantiates ZERO thunks (even with an unreflected parameter type!)
//     5) CYSIGYR_EDITOR_META(...) discards all tooltip/category strings in the preprocessor
//     6) Field reflection & SchemaExporter JSON still work cleanly in stripped Shipping mode!
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"
#include "cysigyr/Macros.h"

#include <type_traits>

static_assert(CYSIGYR_ENABLED == 1, "StrippedModesTest requires CYSIGYR_ENABLED=1");
static_assert(CYSIGYR_WITH_EDITOR_META == 0, "StrippedModesTest requires CYSIGYR_WITH_EDITOR_META=0");
static_assert(CYSIGYR_WITH_SCRIPT_BINDINGS == 0, "StrippedModesTest requires CYSIGYR_WITH_SCRIPT_BINDINGS=0");
static_assert(CYSIGYR_WITH_SERIALIZATION_META == 0, "StrippedModesTest requires CYSIGYR_WITH_SERIALIZATION_META=0");

using namespace cysigyr;

// Structural stripping proofs at compile time!
template <typename T>
concept HasEditorMember = requires(const T& x) { x.editor; };

template <typename T>
concept HasAttributesMember = requires(const T& x) { x.attributes; };

template <typename T>
concept HasSerializationMember = requires(const T& x) { x.serialization; };

template <typename T>
concept HasMethodsMember = requires(const T& x) { x.methods; };

template <typename T>
concept HasSignalsMember = requires(const T& x) { x.signals; };

static_assert(!HasEditorMember<FieldMeta>, "FieldMeta::editor must be stripped when CYSIGYR_WITH_EDITOR_META=0");
static_assert(!HasAttributesMember<FieldMeta>, "FieldMeta::attributes must be stripped when CYSIGYR_WITH_EDITOR_META=0");
static_assert(!HasSerializationMember<FieldMeta>, "FieldMeta::serialization must be stripped when CYSIGYR_WITH_SERIALIZATION_META=0");
static_assert(!HasEditorMember<TypeMeta>, "TypeMeta::editor must be stripped when CYSIGYR_WITH_EDITOR_META=0");
static_assert(!HasMethodsMember<TypeMeta>, "TypeMeta::methods must be stripped when CYSIGYR_WITH_SCRIPT_BINDINGS=0");
static_assert(!HasSignalsMember<TypeMeta>, "TypeMeta::signals must be stripped when CYSIGYR_WITH_SCRIPT_BINDINGS=0");
static_assert(!HasEditorMember<EnumMeta>, "EnumMeta::editor must be stripped when CYSIGYR_WITH_EDITOR_META=0");

namespace {

// Intentionally has NO CYSIGYR_DECLARE_TYPE_NAME!
// If method<...>() tried to instantiate a thunk or ParamMeta, compilation would FAIL with static_assert!
struct UnreflectedOpaquePayload {
    int secret = 7;
};

struct ShippingComponent {
    f32 speed = 6.5f;
    i32 ammo = 30;
    Signal<f32> onSpeedChanged;

    void applySecret(UnreflectedOpaquePayload p) { ammo += p.secret; }
};

} // namespace

CYSIGYR_REFLECT(ShippingComponent, "shipping.Component") {
    type.flags(TypeFlags::Component)
        .editor(CYSIGYR_EDITOR_META("STRIPPED_CAT", "STRIPPED_TYPE_TOOLTIP"))
        .scriptAttribute(script_attr::kName, "STRIPPED_SCRIPT_NAME_SENTINEL");

    type.field<&ShippingComponent::speed>("speed", 1)
        .editor(CYSIGYR_EDITOR_META("Movement", "STRIPPED_FIELD_TOOLTIP_SENTINEL", 0.0, 50.0))
        .flags(FieldFlags::EditAnywhere | FieldFlags::Replicated)
        .serialization(CYSIGYR_SERIALIZATION_META(2, 0, true));

    type.field<&ShippingComponent::ammo>("ammo", 2)
        .flags(FieldFlags::Replicated)
        .scriptAttribute(script_attr::kDeprecated, "STRIPPED_SCRIPT_DEPRECATION_SENTINEL");

    // Proof: method & signal compile to constexpr no-ops with ZERO thunk instantiation!
    type.method<&ShippingComponent::applySecret>("applySecret", {"payload"})
        .flags(MethodFlags::ScriptCallable);

    type.signal<&ShippingComponent::onSpeedChanged>("onSpeedChanged", {"newSpeed"})
        .flags(SignalFlags::ScriptBindable);
}

CYSIGYR_TEST(StrippedFieldReflectionStillWorks) {
    TypeRegistry& reg = TypeRegistry::global();
    const TypeMeta* meta = reg.findType<ShippingComponent>();
    CYSIGYR_REQUIRE(meta != nullptr);
    CYSIGYR_CHECK(meta->fields.size() == 2);

    ShippingComponent comp{};
    AnyMutView view = AnyMutView::from(comp);
    CYSIGYR_CHECK(reg.getField(view, "speed").value().tryGet<f32>() == 6.5f);
    CYSIGYR_CHECK(reg.setField(view, "ammo", Variant(static_cast<i32>(99))).ok());
    CYSIGYR_CHECK(comp.ammo == 99);
}

CYSIGYR_TEST(StrippedSchemaJsonReflectsDisabledFeatures) {
    const std::string json = SchemaExporter::exportJson(TypeRegistry::global());
    CYSIGYR_CHECK(json.find("\"editorMeta\": false") != std::string::npos);
    CYSIGYR_CHECK(json.find("\"scriptBindings\": false") != std::string::npos);
    CYSIGYR_CHECK(json.find("\"serializationMeta\": false") != std::string::npos);
    // Build sentinel substrings dynamically so the literal itself only appears inside
    // CYSIGYR_EDITOR_META(...) / type.method<...>(), enabling binary-level stripping audit!
    const std::string s1 = std::string("STRIPPED_FIELD_") + "TOOLTIP_SENTINEL";
    const std::string s2 = std::string("STRIPPED_TYPE_") + "TOOLTIP";
    const std::string s3 = std::string("apply") + "Secret";
    const std::string s4 = std::string("onSpeed") + "Changed";
    const std::string s5 = std::string("STRIPPED_SCRIPT_") + "NAME_SENTINEL";
    CYSIGYR_CHECK(json.find(s5) == std::string::npos);
    CYSIGYR_CHECK(json.find("\"scriptAttributes\"") == std::string::npos);
    CYSIGYR_CHECK(json.find(s1) == std::string::npos);
    CYSIGYR_CHECK(json.find(s2) == std::string::npos);
    CYSIGYR_CHECK(json.find(s3) == std::string::npos);
    CYSIGYR_CHECK(json.find(s4) == std::string::npos);
    CYSIGYR_CHECK(json.find("\"speed\"") != std::string::npos);
}

int main() {
    // The host owns the global registry: installed here, with every CYSIGYR_REFLECT declaration registered,
    // and destroyed (nothing left allocated) when main returns.
    const cysigyr::GlobalRegistryScope registry;
    return cysigyr::test::runAll("CySigyr.StrippedModesTest");
}
