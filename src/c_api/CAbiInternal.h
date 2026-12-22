// CySigyr - CAbiInternal.h
// Conversions shared by the C ABI translation units (cysigyr_c.cpp, cysigyr_script_c.cpp). Not installed.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/c_api/cysigyr_c.h"
#include "cysigyr/core/Variant.h"

#include <string>

namespace cysigyr::cabi {

/// How a C variant holds what it points at (see "Callables" in cysigyr_c.h).
enum class CValue : u8 {
    Borrowed, ///< Strings are views, a callable is not owned (the C side keeps its reference).
    Owned,    ///< A callable carries one reference; strings are copied when read back into C++.
};

/// Most arguments one C call converts on the stack (MethodMeta::kMaxParams).
inline constexpr usize kMaxCallArgs = 16;

[[nodiscard]] cysigyr_status_t mapStatus(cysokl::Status s) noexcept;
[[nodiscard]] cysokl::Status toStatus(cysigyr_status_t s) noexcept;

/// Borrowed: strings stay views of the C bytes, a callable is retained. Owned: strings are copied, a callable
/// reference is adopted.
[[nodiscard]] Variant fromCVariant(const cysigyr_variant_t& cv, CValue mode = CValue::Borrowed) noexcept;

/// Converts `v` to its C representation. Strings point directly into `v` (or into the string it views), so
/// `v` must outlive `out` — except when `scratch` is given: OwnedString bytes are then copied into it. Owned: a
/// callable gets a new reference for the caller. An object C has no kind for (InlinePod, HeapObject) is given as a
/// CONST_PTR into `v` when borrowed; owned, it is refused: CYSIGYR_ERR_NOT_SUPPORTED, `out` VOID with its TypeId.
/// Never fails when borrowed.
[[nodiscard]] cysigyr_status_t toCVariant(const Variant& v, cysigyr_variant_t& out, std::string* scratch,
                                          CValue mode = CValue::Borrowed);

/// Per-thread copy of the last OwnedString returned to C (see lifetime notes in cysigyr_c.h).
[[nodiscard]] std::string* resultScratch() noexcept;

} // namespace cysigyr::cabi
