// CySigyr - Audit20261222Regression.cpp
// Regression tests for the findings of the 2026-12-22 library audit. Each test names the finding it locks down
// (B4, B5, ...).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"
#include "cysigyr/Macros.h"

#include <cmath>
#include <limits>
#include <string>

using namespace cysigyr;

namespace {

struct A22Numbers {
    f32 f = 1.0f;
    f64 d = 1.0;
    u8 b = 1;
    u32 u = 1;
    u64 w = 1;
    f32 lastF = 0.0f;
    u32 lastU = 0;

    void setF(f32 v) { lastF = v; }
    void setU(u32 v) { lastU = v; }
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22Numbers, "a22.Numbers");

namespace {

void describeNumbers(TypeBuilder<A22Numbers>& type) {
    type.field<&A22Numbers::f>("f");
    type.field<&A22Numbers::d>("d");
    type.field<&A22Numbers::b>("b");
    type.field<&A22Numbers::u>("u");
    type.field<&A22Numbers::w>("w");
    type.method<&A22Numbers::setF>("setF", {"v"});
    type.method<&A22Numbers::setU>("setU", {"v"});
}

template <typename T>
[[nodiscard]] cysokl::Status reflectInto(TypeRegistry& registry, std::string_view name,
                                         void (*describe)(TypeBuilder<T>&), ModuleId module = kDefaultModuleId) {
    TypeBuilder<T> builder(name, module);
    describe(builder);
    return registry.registerType(std::move(builder).build());
}

} // namespace

// ---------------------------------------------------------------------------------------------------
// B4: a finite number no f32 is near became an infinity, and the call succeeded
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(B4_FiniteNumberOutOfF32RangeIsRefused) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Numbers>(registry, "a22.Numbers", &describeNumbers).ok());
    A22Numbers object;
    const AnyMutView view = AnyMutView::from(object);

    for (const f64 tooLarge : {1e39, -1e39, std::numeric_limits<f64>::max(), 3.5e38}) {
        CYSIGYR_CHECK(registry.setField(view, "f", Variant(tooLarge)).code() == cysokl::ErrorCode::OutOfRange);
        CYSIGYR_CHECK(object.f == 1.0f); // untouched
        const Variant args[] = {Variant(tooLarge)};
        const auto called = registry.invoke(view, "setF", args);
        CYSIGYR_CHECK(called.failed() && called.status().code() == cysokl::ErrorCode::OutOfRange);
        CYSIGYR_CHECK(object.lastF == 0.0f);
    }
}

CYSIGYR_TEST(B4_ValuesThatFitOrAreAlreadyInfiniteStillPass) {
    constexpr f32 kMax = std::numeric_limits<f32>::max();
    // The shortest text of the largest f32, "3.4028235e38", reads as an f64 slightly above it: still that f32.
    CYSIGYR_CHECK(Variant(3.4028235e38).extract<f32>().value() == kMax);
    CYSIGYR_CHECK(Variant(-3.4028235e38).extract<f32>().value() == -kMax);
    CYSIGYR_CHECK(Variant(static_cast<f64>(kMax)).extract<f32>().value() == kMax);
    CYSIGYR_CHECK(Variant(0.1).extract<f32>().value() == 0.1f);
    CYSIGYR_CHECK(Variant(1e-60).extract<f32>().value() == 0.0f); // underflow rounds to zero: not an infinity
    CYSIGYR_CHECK(Variant(std::numeric_limits<u64>::max()).extract<f32>().value() == 18446744073709551616.0f);
    // An infinity or a NaN is what the caller gave, not an accident of the conversion.
    CYSIGYR_CHECK(std::isinf(Variant(std::numeric_limits<f64>::infinity()).extract<f32>().value()));
    CYSIGYR_CHECK(std::isnan(Variant(std::numeric_limits<f64>::quiet_NaN()).extract<f32>().value()));
    CYSIGYR_CHECK(Variant(1e39).extract<f64>().value() == 1e39);
}

// ---------------------------------------------------------------------------------------------------
// B5: a whole floating-point number was refused by every unsigned parameter and field
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(B5_WholeRealIsAnUnsignedValue) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Numbers>(registry, "a22.Numbers", &describeNumbers).ok());
    A22Numbers object;
    const AnyMutView view = AnyMutView::from(object);

    const Variant three[] = {Variant(3.0)};
    CYSIGYR_CHECK(registry.invoke(view, "setU", three).ok());
    CYSIGYR_CHECK(object.lastU == 3u);
    CYSIGYR_CHECK(registry.setField(view, "u", Variant(4294967295.0)).ok() && object.u == 4294967295u);
    CYSIGYR_CHECK(registry.setField(view, "b", Variant(255.0f)).ok() && object.b == 255u);
    CYSIGYR_CHECK(registry.setField(view, "w", Variant(9223372036854775808.0)).ok() &&
                  object.w == 9223372036854775808ull);
    CYSIGYR_CHECK(Variant(0.0).asU64() == std::optional<u64>(0));
    CYSIGYR_CHECK(Variant(-0.0).asU64() == std::optional<u64>(0));
}

CYSIGYR_TEST(B5_OtherRealsAreStillRefusedByUnsigned) {
    CYSIGYR_CHECK(Variant(256.0).extract<u8>().status().code() == cysokl::ErrorCode::OutOfRange);
    CYSIGYR_CHECK(Variant(4294967296.0).extract<u32>().status().code() == cysokl::ErrorCode::OutOfRange);
    for (const f64 refused : {2.5, -1.0, 18446744073709551616.0, 1e300, std::numeric_limits<f64>::infinity(),
                              std::numeric_limits<f64>::quiet_NaN()}) {
        CYSIGYR_CHECK(!Variant(refused).asU64().has_value());
        CYSIGYR_CHECK(Variant(refused).extract<u32>().failed());
    }
}

int main() { return cysigyr::test::runAll("CySigyr.Audit20261222Regression"); }
