// CySigyr - Version.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/core/Version.h"
#include "cysigyr/core/AbiGuard.h"

#if CYSIGYR_ENABLED
// Defined only for the flag combination Core is built with; see AbiGuard.h.
extern "C" CYSIGYR_API const int CYSIGYR_ABI_CONFIG_SYMBOL = 1;
#endif

namespace cysigyr {

cysokl::Version linkedVersion() noexcept { return kCySigyrVersion; }

const char* versionString() noexcept { return CYSIGYR_VERSION_STRING; }

} // namespace cysigyr
