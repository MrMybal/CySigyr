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
};

struct DefaultModuleComponent {
    i32 value = 2;
};

} // namespace

CYSIGYR_REFLECT(NamedModuleComponent, "named.Component") {
    type.field<&NamedModuleComponent::value>("value");
}

CYSIGYR_REFLECT_IN_MODULE(kDefaultModuleId, DefaultModuleComponent, "named.DefaultComponent") {
    type.field<&DefaultModuleComponent::value>("value");
}

CYSIGYR_TEST(CurrentModuleNameDefinitionSetsTheModule) {
    TypeRegistry& registry = TypeRegistry::global();
    const TypeMeta* named = registry.findType("named.Component");
    CYSIGYR_REQUIRE(named != nullptr);
    CYSIGYR_CHECK(named->moduleId == ModuleId::fromName("tests.named_module"));

    // Removing that module removes its types only, and re-registering brings them back.
    CYSIGYR_CHECK(registry.unregisterModule(ModuleId::fromName("tests.named_module")) == 1);
    CYSIGYR_CHECK(registry.findType("named.Component") == nullptr);
    CYSIGYR_CHECK(registry.findType("named.DefaultComponent") != nullptr);
    CYSIGYR_CHECK(registry.registerStaticDeclarations() == 1);
    CYSIGYR_CHECK(registry.findType("named.Component") != nullptr);
}

int main() {
    const GlobalRegistryScope registry;
    return cysigyr::test::runAll("CySigyr.ModuleNameRegression");
}
