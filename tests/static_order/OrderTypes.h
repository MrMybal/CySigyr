// CySigyr - static_order/OrderTypes.h
// Shared by cysigyr_static_order_ab and cysigyr_static_order_ba: the same three sources linked in two orders.
// "order.Shared" is declared by two modules (alpha and beta); whatever the static-initialization order, the
// registry must keep the declaration of the lower module id and refuse the other one.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/CySigyr.h"

namespace order {

inline constexpr const char* kAlphaModule = "order.alpha";
inline constexpr const char* kBetaModule = "order.beta";

struct SharedFromAlpha {
    cysigyr::i32 fromAlpha = 1;
};

struct SharedFromBeta {
    cysigyr::i32 fromBeta = 2;
};

struct AlphaOnly {
    cysigyr::i32 a = 3;
};

struct BetaOnly {
    cysigyr::i32 b = 4;
};

} // namespace order
