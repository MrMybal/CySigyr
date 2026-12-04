// CYSIGYR_ENABLED=0: CYSIGYR_REFLECT compiles away, CySigyr::Headers only.

#include <cysigyr/Macros.h>

#include <cstdio>

struct OffComp {
    int x = 7;
};

CYSIGYR_REFLECT(OffComp, "smoke.Off") {
    type.field<&OffComp::x>("x", 1);
}

int main() {
    const OffComp c{};
    const bool ok = c.x == 7;
    std::puts(ok ? "cysigyr_consumer_off: OK" : "cysigyr_consumer_off: FAILED");
    return ok ? 0 : 1;
}
