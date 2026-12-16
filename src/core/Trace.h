// CySigyr - optional CyInsightLib instrumentation of the compiled sources (CYSIGYR_TRACE).
// Private to the .cpp files: the public headers never include the SDK, so ON and OFF consumers share one ABI.
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

// Not defined (sources compiled by a host's own build): follow CYINSIGHTLIB_ENABLED, like the other Cy* libraries.
#if !defined(CYSIGYR_TRACE_ENABLED) && defined(CYINSIGHTLIB_ENABLED)
#define CYSIGYR_TRACE_ENABLED CYINSIGHTLIB_ENABLED
#endif

#if defined(CYSIGYR_TRACE_ENABLED) && CYSIGYR_TRACE_ENABLED
#define CYSIGYR_DETAIL_TRACE_ON 1
#include <CyInsightLib/Macros.hpp>
static_assert(CYINSIGHTLIB_ENABLED, "The shared CyInsightLib package must enable its instrumentation macros");

#define CYSIGYR_TRACE_SCOPE(name) CYI_SCOPE(name)
#define CYSIGYR_TRACE_LOG(level, category, message) CYI_LOG(level, category, message)
#define CYSIGYR_TRACE_VALUE_DEFINE(id, name, unit, type) CYI_VALUE_DEFINE(id, name, unit, type)
#define CYSIGYR_TRACE_VALUE_SET(id, value) CYI_VALUE_SET(id, value)
/// A site created at run time (locks: setup paths only). Same name, file and line: same site, across hot reloads.
#define CYSIGYR_TRACE_MAKE_SITE(name)                                                                                \
    static_cast<const void*>(::cyi::MakeSite((name), __FILE__, static_cast<std::uint32_t>(__LINE__), "CySigyr"))
/// A scope on a site from CYSIGYR_TRACE_MAKE_SITE, stored as `const void*` (a null site records nothing).
#define CYSIGYR_TRACE_DYNAMIC_SCOPE(site)                                                                            \
    const ::cysigyr::detail::TraceDynamicScope CYSIGYR_TRACE_DETAIL_JOIN(cysigyrTraceScope_, __LINE__) { site }
#define CYSIGYR_TRACE_DETAIL_JOIN_INNER(a, b) a##b
#define CYSIGYR_TRACE_DETAIL_JOIN(a, b) CYSIGYR_TRACE_DETAIL_JOIN_INNER(a, b)

namespace cysigyr::detail {
class TraceDynamicScope {
public:
    explicit TraceDynamicScope(const void* site) noexcept
        : token_(::cyi::ScopeBegin(static_cast<const ::cyi::Site*>(site))) {}
    ~TraceDynamicScope() { ::cyi::ScopeEnd(token_); }
    TraceDynamicScope(const TraceDynamicScope&) = delete;
    TraceDynamicScope& operator=(const TraceDynamicScope&) = delete;

private:
    ::cyi::ScopeToken token_;
};
} // namespace cysigyr::detail
#else
#define CYSIGYR_DETAIL_TRACE_ON 0
// Disabled: the arguments disappear, with any SDK name and any side effect.
#define CYSIGYR_TRACE_SCOPE(...) ((void)0)
#define CYSIGYR_TRACE_LOG(...) ((void)0)
#define CYSIGYR_TRACE_VALUE_DEFINE(...) static_assert(true, "")
#define CYSIGYR_TRACE_VALUE_SET(...) ((void)0)
#define CYSIGYR_TRACE_MAKE_SITE(...) (static_cast<const void*>(nullptr))
#define CYSIGYR_TRACE_DYNAMIC_SCOPE(...) ((void)0)
#endif
