// CySigyr - static_order/OrderMain.cpp
// Built twice, with the sources in opposite link orders (cysigyr_static_order_ab / _ba). Both programs must find
// the same registration: the duplicate "order.Shared" is kept from the lower module id, the other is refused.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "OrderTypes.h"

#include <cstdio>

int main() {
    using namespace cysigyr;
    const ModuleId alpha = ModuleId::fromName(order::kAlphaModule);
    const ModuleId beta = ModuleId::fromName(order::kBetaModule);
    const bool alphaWins = alpha.value() < beta.value();

    const GlobalRegistryScope scope;
    const TypeRegistry& registry = TypeRegistry::global();

    int failures = 0;
    const auto check = [&failures](bool condition, const char* what) {
        if (!condition) {
            ++failures;
            std::fprintf(stderr, "  FAIL: %s\n", what);
        }
    };

    check(TypeRegistry::staticDeclarationCount() == 4, "four static declarations");
    check(registry.typeCount() == 3, "three types registered (one duplicate refused)");
    check(registry.findType("order.AlphaOnly") != nullptr, "order.AlphaOnly registered");
    check(registry.findType("order.BetaOnly") != nullptr, "order.BetaOnly registered");

    const TypeMeta* shared = registry.findType("order.Shared");
    check(shared != nullptr, "order.Shared registered");
    if (shared != nullptr) {
        check(shared->moduleId == (alphaWins ? alpha : beta), "order.Shared kept from the lower module id");
        check(shared->findField(alphaWins ? "fromAlpha" : "fromBeta") != nullptr, "winner's field present");
        check(shared->findField(alphaWins ? "fromBeta" : "fromAlpha") == nullptr, "loser's field absent");
    }
    const auto refused = registry.staticRegistrationFailures();
    check(refused.size() == 1 && refused.front().rfind("order.Shared:", 0) == 0, "exactly one refusal: order.Shared");

    std::printf("[suite] CySigyr.StaticOrder: winner=%s, %s\n", alphaWins ? order::kAlphaModule : order::kBetaModule,
                failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
