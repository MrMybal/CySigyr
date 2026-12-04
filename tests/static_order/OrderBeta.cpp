// CySigyr - static_order/OrderBeta.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "OrderTypes.h"

CYSIGYR_REFLECT_IN_MODULE(::cysigyr::ModuleId::fromName(order::kBetaModule), order::SharedFromBeta, "order.Shared") {
    type.field<&order::SharedFromBeta::fromBeta>("fromBeta");
}

CYSIGYR_REFLECT_IN_MODULE(::cysigyr::ModuleId::fromName(order::kBetaModule), order::BetaOnly, "order.BetaOnly") {
    type.field<&order::BetaOnly::b>("b");
}
