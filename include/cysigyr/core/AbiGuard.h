// CySigyr - AbiGuard.h
// Link-time detection of mismatched compile-out flags between CySigyr Core and its consumers.
//
// CYSIGYR_WITH_EDITOR_META / _SCRIPT_BINDINGS / _SERIALIZATION_META change the layout of TypeMeta,
// FieldMeta, ... . A consumer compiled with different values than the Core library it links against
// would silently corrupt memory (ODR violation). This header turns that mistake into a link error:
//   - MSVC / clang-cl: `#pragma detect_mismatch` (LNK2038 names the offending flag).
//   - Other toolchains: every consumer object references a symbol whose name encodes the flag
//     combination; Core defines only the symbol for the combination it was built with (undefined
//     reference otherwise).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Config.h"
#include "cysigyr/core/Version.h"

#if CYSIGYR_ENABLED

#define CYSIGYR_ABI_CAT_IMPL(a, b, c, d) a##_E##b##_S##c##_Z##d
#define CYSIGYR_ABI_CAT(a, b, c, d) CYSIGYR_ABI_CAT_IMPL(a, b, c, d)
/// Symbol name encoding the active flag combination, e.g. cysigyr_abi_cfg_E1_S1_Z1.
#define CYSIGYR_ABI_CONFIG_SYMBOL                                                                  \
    CYSIGYR_ABI_CAT(cysigyr_abi_cfg, CYSIGYR_WITH_EDITOR_META, CYSIGYR_WITH_SCRIPT_BINDINGS,       \
                    CYSIGYR_WITH_SERIALIZATION_META)

// MSVC / clang-cl: the `#pragma detect_mismatch` records live in Config.h (included by every header).

extern "C" {
CYSIGYR_API extern const int CYSIGYR_ABI_CONFIG_SYMBOL;
}

#if !defined(_MSC_VER) && !defined(CYSIGYR_CORE_BUILDING)
namespace cysigyr::detail {
// `used` forces emission (and therefore the symbol reference) in every consumer object file.
[[gnu::used]] inline const int* const kAbiConfigCheck = &CYSIGYR_ABI_CONFIG_SYMBOL;
} // namespace cysigyr::detail
#endif

#endif // CYSIGYR_ENABLED
