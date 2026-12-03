// CySigyr - SharedModulePlugin.cpp
// Separate DLL plugin used in shared builds (CYSIGYR_BUILD_SHARED=ON) to prove that
// TypeRegistry::global() is shared across DLL boundaries and supports Hot-Reload unregistration.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/CySigyr.h"

#if defined(_WIN32)
#define CYSIGYR_TEST_PLUGIN_API __declspec(dllexport)
#else
#define CYSIGYR_TEST_PLUGIN_API __attribute__((visibility("default")))
#endif

using namespace cysigyr;

namespace {

struct DllPluginComponent {
    i32 magic = 1337;
    i32 doubleMagic() const noexcept { return magic * 2; }
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(DllPluginComponent, "dllplugin.Component");

extern "C" {

CYSIGYR_TEST_PLUGIN_API int cysigyr_test_plugin_register(void) {
    const ModuleId mod = ModuleId::fromName("SharedTestPluginDLL");
    ModuleRegistrationScope scope(TypeRegistry::global(), mod, /*autoUnregister=*/false);
    const cysokl::Status st = scope.reflect<DllPluginComponent>("dllplugin.Component", [](auto& type) {
        type.template field<&DllPluginComponent::magic>("magic", 1);
        type.template method<&DllPluginComponent::doubleMagic>("doubleMagic")
            .flags(MethodFlags::ScriptCallable);
    });
    return st.ok() ? 0 : 1;
}

CYSIGYR_TEST_PLUGIN_API int cysigyr_test_plugin_unregister(void) {
    const ModuleId mod = ModuleId::fromName("SharedTestPluginDLL");
    return TypeRegistry::global().unregisterModule(mod) == 1 ? 0 : 1;
}

} // extern "C"
