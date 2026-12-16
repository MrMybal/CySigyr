// CySigyr - when CYSIGYR_TRACE_ENABLED is not defined, the sources follow CYINSIGHTLIB_ENABLED: a host that compiles
// them itself defines only that one, as for the other Cy* libraries. Built without CYSIGYR_TRACE_ENABLED, once with
// CYINSIGHTLIB_ENABLED=0 and, when tracing is available, once against the CyInsightLib runtime (which defines it to 1).
// CYSIGYR_TEST_EXPECT_TRACE gives the expected state.
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#if defined(CYSIGYR_TRACE_ENABLED)
#error "This test checks the default: CYSIGYR_TRACE_ENABLED must not be defined"
#endif
#if !defined(CYINSIGHTLIB_ENABLED) || !defined(CYSIGYR_TEST_EXPECT_TRACE)
#error "Build with CYINSIGHTLIB_ENABLED and CYSIGYR_TEST_EXPECT_TRACE"
#endif

#include "../src/core/Trace.h"

static_assert(CYSIGYR_TRACE_ENABLED == CYINSIGHTLIB_ENABLED, "CYSIGYR_TRACE_ENABLED follows CYINSIGHTLIB_ENABLED");
static_assert(CYSIGYR_DETAIL_TRACE_ON == CYSIGYR_TEST_EXPECT_TRACE, "the trace macros follow CYINSIGHTLIB_ENABLED");

int main() { return 0; }
