// CySigyr - SharedRegistryAcrossDlls.cpp
// Proves that executable and separate plugin DLL share a single TypeRegistry::global() instance.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"

#if defined(_WIN32)
#define CYSIGYR_TEST_PLUGIN_IMPORT __declspec(dllimport)
#else
#define CYSIGYR_TEST_PLUGIN_IMPORT
#endif

extern "C" {
CYSIGYR_TEST_PLUGIN_IMPORT int cysigyr_test_plugin_register(void);
CYSIGYR_TEST_PLUGIN_IMPORT int cysigyr_test_plugin_unregister(void);
}

using namespace cysigyr;

CYSIGYR_TEST(SharedRegistryAcrossDllBoundary) {
    TypeRegistry& reg = TypeRegistry::global();
    CYSIGYR_CHECK(reg.findType("dllplugin.Component") == nullptr);

    CYSIGYR_REQUIRE(cysigyr_test_plugin_register() == 0);

    const TypeMeta* meta = reg.findType("dllplugin.Component");
    CYSIGYR_REQUIRE(meta != nullptr);
    CYSIGYR_CHECK(meta->id == TypeId::fromName("dllplugin.Component"));

    AnyMutView inst = meta->createInstance();
    CYSIGYR_REQUIRE(inst.isValid());
    CYSIGYR_CHECK(reg.getField(inst, "magic").value().tryGet<i32>() == 1337);
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    CYSIGYR_CHECK(reg.invoke(inst, "doubleMagic").value().tryGet<i32>() == 2674);
#endif
    meta->destroyInstance(inst);

    CYSIGYR_REQUIRE(cysigyr_test_plugin_unregister() == 0);
    CYSIGYR_CHECK(reg.findType("dllplugin.Component") == nullptr);
}

int main() {
    // The host owns the global registry: installed here, with every CYSIGYR_REFLECT declaration registered,
    // and destroyed (nothing left allocated) when main returns.
    const cysigyr::GlobalRegistryScope registry;
    return cysigyr::test::runAll("CySigyr.SharedRegistryAcrossDlls");
}
