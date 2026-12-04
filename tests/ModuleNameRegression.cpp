// CySigyr - ModuleNameRegression.cpp
// Built with CYSIGYR_CURRENT_MODULE_NAME="tests.named_module" (CMake): every plain CYSIGYR_REFLECT of this
// translation unit belongs to that module, so the host can remove this module's types alone.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"

using namespace cysigyr;

namespace {

struct NamedModuleComponent {
    i32 value = 1;
    cysokl::Vector<i64> samples; // declares the container type cysokl.Vector<i64> in this translation unit's module
};

struct DefaultModuleComponent {
    i32 value = 2;
};

} // namespace

CYSIGYR_REFLECT(NamedModuleComponent, "named.Component") {
    type.field<&NamedModuleComponent::value>("value");
    type.field<&NamedModuleComponent::samples>("samples");
}

CYSIGYR_REFLECT_IN_MODULE(kDefaultModuleId, DefaultModuleComponent, "named.DefaultComponent") {
    type.field<&DefaultModuleComponent::value>("value");
}

CYSIGYR_TEST(CurrentModuleNameDefinitionSetsTheModule) {
    TypeRegistry& registry = TypeRegistry::global();
    const TypeMeta* named = registry.findType("named.Component");
    CYSIGYR_REQUIRE(named != nullptr);
    CYSIGYR_CHECK(named->moduleId == ModuleId::fromName("tests.named_module"));
    // Container types are declared in the module of the translation unit that uses them.
    const TypeMeta* samples = registry.findType("cysokl.Vector<i64>");
    CYSIGYR_REQUIRE(samples != nullptr);
    CYSIGYR_CHECK(samples->moduleId == ModuleId::fromName("tests.named_module"));

    // Removing that module removes its types only, and re-registering brings them back.
    CYSIGYR_CHECK(registry.unregisterModule(ModuleId::fromName("tests.named_module")) == 2);
    CYSIGYR_CHECK(registry.findType("named.Component") == nullptr);
    CYSIGYR_CHECK(registry.findType("cysokl.Vector<i64>") == nullptr);
    CYSIGYR_CHECK(registry.findType("named.DefaultComponent") != nullptr);
    CYSIGYR_CHECK(registry.registerStaticDeclarations() == 2);
    CYSIGYR_CHECK(registry.findType("named.Component") != nullptr);
    CYSIGYR_CHECK(registry.findType("cysokl.Vector<i64>") != nullptr);
}

int main() {
    const GlobalRegistryScope registry;
    return cysigyr::test::runAll("CySigyr.ModuleNameRegression");
}
