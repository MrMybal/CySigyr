// CySigyr - Config.h
// Compile-out and granular stripping preprocessor switches (header-only, zero includes).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#ifndef CYSIGYR_ENABLED
#define CYSIGYR_ENABLED 1
#endif

#if !CYSIGYR_ENABLED
#undef CYSIGYR_WITH_EDITOR_META
#define CYSIGYR_WITH_EDITOR_META 0
#undef CYSIGYR_WITH_SCRIPT_BINDINGS
#define CYSIGYR_WITH_SCRIPT_BINDINGS 0
#undef CYSIGYR_WITH_SERIALIZATION_META
#define CYSIGYR_WITH_SERIALIZATION_META 0
#else
#ifndef CYSIGYR_WITH_EDITOR_META
#define CYSIGYR_WITH_EDITOR_META 1
#endif
#ifndef CYSIGYR_WITH_SCRIPT_BINDINGS
#define CYSIGYR_WITH_SCRIPT_BINDINGS 1
#endif
#ifndef CYSIGYR_WITH_SERIALIZATION_META
#define CYSIGYR_WITH_SERIALIZATION_META 1
#endif
#endif

// ABI guard (see AbiGuard.h): every object file that includes a CySigyr header records the flag values,
// so linking objects built with different values fails with LNK2038 naming the flag.
#if CYSIGYR_ENABLED && defined(_MSC_VER)
#define CYSIGYR_CONFIG_STR_IMPL(x) #x
#define CYSIGYR_CONFIG_STR(x) CYSIGYR_CONFIG_STR_IMPL(x)
#pragma detect_mismatch("CYSIGYR_WITH_EDITOR_META", CYSIGYR_CONFIG_STR(CYSIGYR_WITH_EDITOR_META))
#pragma detect_mismatch("CYSIGYR_WITH_SCRIPT_BINDINGS", CYSIGYR_CONFIG_STR(CYSIGYR_WITH_SCRIPT_BINDINGS))
#pragma detect_mismatch("CYSIGYR_WITH_SERIALIZATION_META", CYSIGYR_CONFIG_STR(CYSIGYR_WITH_SERIALIZATION_META))
#endif
