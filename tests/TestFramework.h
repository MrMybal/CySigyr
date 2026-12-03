// CySigyr - TestFramework.h
// Minimal zero-dependency test harness for CySigyr test binaries.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace cysigyr::test {

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

inline int& failureCount() {
    static int count = 0;
    return count;
}

struct AutoRegister {
    AutoRegister(const char* name, void (*fn)()) { registry().push_back(TestCase{name, fn}); }
};

inline void recordFailure(const char* file, int line, const char* expr) {
    ++failureCount();
    std::fprintf(stderr, "  FAIL %s:%d: %s\n", file, line, expr);
}

inline int runAll(const char* suiteName) {
    int passed = 0;
    int failed = 0;
    std::printf("[suite] %s (%zu tests)\n", suiteName, registry().size());
    for (const TestCase& tc : registry()) {
        const int before = failureCount();
        tc.fn();
        if (failureCount() == before) {
            ++passed;
        } else {
            ++failed;
            std::fprintf(stderr, "  [FAILED] %s\n", tc.name);
        }
    }
    std::printf("[suite] %s: %d passed, %d failed\n", suiteName, passed, failed);
    return failed == 0 ? 0 : 1;
}

} // namespace cysigyr::test

#define CYSIGYR_TEST(Name)                                                                         \
    static void cysigyr_test_fn_##Name();                                                          \
    static const ::cysigyr::test::AutoRegister cysigyr_test_reg_##Name(#Name,                      \
                                                                       &cysigyr_test_fn_##Name);   \
    static void cysigyr_test_fn_##Name()

#define CYSIGYR_CHECK(expr)                                                                        \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            ::cysigyr::test::recordFailure(__FILE__, __LINE__, #expr);                             \
        }                                                                                          \
    } while (false)

#define CYSIGYR_REQUIRE(expr)                                                                      \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            ::cysigyr::test::recordFailure(__FILE__, __LINE__, #expr);                             \
            return;                                                                                \
        }                                                                                          \
    } while (false)
