// CySigyr - static_order/OrderAlpha.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "OrderTypes.h"

CYSIGYR_REFLECT_IN_MODULE(::cysigyr::ModuleId::fromName(order::kAlphaModule), order::SharedFromAlpha, "order.Shared") {
    type.field<&order::SharedFromAlpha::fromAlpha>("fromAlpha");
}

CYSIGYR_REFLECT_IN_MODULE(::cysigyr::ModuleId::fromName(order::kAlphaModule), order::AlphaOnly, "order.AlphaOnly") {
    type.field<&order::AlphaOnly::a>("a");
}
