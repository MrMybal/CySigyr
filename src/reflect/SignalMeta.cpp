// CySigyr - SignalMeta.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/reflect/SignalMeta.h"

#include <atomic>

namespace cysigyr::detail {

SignalConnectionId nextSignalConnectionId() noexcept {
    static std::atomic<u64> gCounter{1};
    return gCounter.fetch_add(1, std::memory_order_relaxed);
}

} // namespace cysigyr::detail
