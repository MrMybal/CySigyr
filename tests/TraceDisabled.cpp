// CySigyr - compile-out contract of the instrumentation: no SDK include, symbol or argument evaluation.
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#include "../src/core/Trace.h"

CYSIGYR_TRACE_VALUE_DEFINE(kDiscarded, missingName(), missingUnit(), UnknownSdkType);

int main() {
    int evaluated = 0;
    CYSIGYR_TRACE_SCOPE((++evaluated, "discarded"));
    CYSIGYR_TRACE_LOG(MissingLevel, missingCategory(), ++evaluated);
    CYSIGYR_TRACE_VALUE_SET(kDiscarded, ++evaluated);
    CYSIGYR_TRACE_VALUE_SET(UnknownMetric, UnknownSdk::value());
    const void* site = CYSIGYR_TRACE_MAKE_SITE((++evaluated, "discarded"));
    CYSIGYR_TRACE_DYNAMIC_SCOPE((++evaluated, site));
    return evaluated + (site == nullptr ? 0 : 1);
}
