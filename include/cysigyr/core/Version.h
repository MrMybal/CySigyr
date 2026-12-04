// CySigyr - Version.h
// Library version (single source of truth parsed by CMakeLists.txt) and DLL export macros.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysokl/platform/Macros.h"
#include "cysokl/types/Version.h"

#define CYSIGYR_VERSION_MAJOR 0
#define CYSIGYR_VERSION_MINOR 1
#define CYSIGYR_VERSION_PATCH 0

/// Encoded as M*1000000 + m*10000 + p (e.g. 0.1.0 -> 10000).
#define CYSIGYR_VERSION (CYSIGYR_VERSION_MAJOR * 1000000 + CYSIGYR_VERSION_MINOR * 10000 + CYSIGYR_VERSION_PATCH)
#define CYSIGYR_VERSION_STRING                                                                     \
    CY_STRINGIFY(CYSIGYR_VERSION_MAJOR) "." CY_STRINGIFY(CYSIGYR_VERSION_MINOR) "." CY_STRINGIFY(CYSIGYR_VERSION_PATCH)

// Per-target export macros so shared builds (CYSIGYR_BUILD_SHARED=ON) cleanly export/import
// Core, ScriptContract and CAbi across DLL/SO boundaries without symbol conflicts.
#if defined(CYSIGYR_SHARED)
#if defined(CYSIGYR_CORE_BUILDING)
#define CYSIGYR_API CY_DLL_EXPORT
#else
#define CYSIGYR_API CY_DLL_IMPORT
#endif
#if defined(CYSIGYR_SCRIPT_BUILDING)
#define CYSIGYR_SCRIPT_API CY_DLL_EXPORT
#else
#define CYSIGYR_SCRIPT_API CY_DLL_IMPORT
#endif
#if defined(CYSIGYR_CABI_BUILDING)
#define CYSIGYR_CABI_API CY_DLL_EXPORT
#else
#define CYSIGYR_CABI_API CY_DLL_IMPORT
#endif
#else
#define CYSIGYR_API
#define CYSIGYR_SCRIPT_API
#define CYSIGYR_CABI_API
#endif

// A class whose vtable lives in a CySigyr shared object (ScriptHost) must be visible as a type on ELF / Mach-O
// (-fvisibility=hidden), or its vtable and type info stay hidden in the library and a user cannot link. Windows
// exports the members one by one instead (CYSIGYR_SCRIPT_API), so the macro is empty there.
#if defined(CYSIGYR_SHARED) && !defined(_WIN32)
#define CYSIGYR_VISIBLE_CLASS __attribute__((visibility("default")))
#else
#define CYSIGYR_VISIBLE_CLASS
#endif

namespace cysigyr {

/// Version of the CySigyr headers being compiled against.
inline constexpr cysokl::Version kCySigyrVersion{
    CYSIGYR_VERSION_MAJOR, CYSIGYR_VERSION_MINOR, CYSIGYR_VERSION_PATCH};

#if !defined(CYSIGYR_ENABLED) || CYSIGYR_ENABLED
/// Version of the compiled CySigyr::Core library actually linked.
[[nodiscard]] CYSIGYR_API cysokl::Version linkedVersion() noexcept;

/// "0.1.0"
[[nodiscard]] CYSIGYR_API const char* versionString() noexcept;
#endif

} // namespace cysigyr
