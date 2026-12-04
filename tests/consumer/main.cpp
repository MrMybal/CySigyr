// Consumer of an installed CySigyr package: the host installs the global registry, the static declarations
// register into it, a field is read through the registry and the C ABI sees the same registry.

#include <cysigyr/CySigyr.h>
#include <cysigyr/c_api/cysigyr_c.h>

#include <cstdio>

struct SmokeComp {
    float v = 42.0f;
};

CYSIGYR_REFLECT(SmokeComp, "smoke.Comp") {
    type.field<&SmokeComp::v>("v", 1);
}

int main() {
    if (cysigyr_global_registry() != nullptr) {
        std::puts("cysigyr_consumer: FAILED (the library created a registry by itself)");
        return 2;
    }
    const cysigyr::GlobalRegistryScope scope; // host-owned global registry + static declarations
    SmokeComp c{};
    auto r = cysigyr::TypeRegistry::global().getField(cysigyr::AnyView::from(c), "v");
    const bool ok = r.ok() && r.value().tryGet<float>() == 42.0f && cysigyr_global_registry() != nullptr;
    std::puts(ok ? "cysigyr_consumer: OK" : "cysigyr_consumer: FAILED");
    return ok ? 0 : 1;
}
