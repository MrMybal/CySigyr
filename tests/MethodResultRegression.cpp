// CySigyr - MethodResultRegression.cpp
// A bound method may return cysokl::Status or cysokl::Result<T> (reflect/TypeBuilder.h, MethodReturnTraits). Its
// caller receives nothing or a T, and a failure of the method is the failure of the call: a script language raises it
// as an error of the script. Reported by Cyngine (second handoff, 2026-12-13), found with CyBryd.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"

#include <string>

using namespace cysigyr;

namespace {

struct ResultTank {
    i32 litres = 10;
    i32 refusals = 0;

    /// Result<T>: the litres left, or a refusal.
    cysokl::Result<i32> take(i32 amount) {
        if (amount > litres) {
            ++refusals;
            return cysokl::Status(cysokl::ErrorCode::OutOfRange, "the tank does not hold that much");
        }
        litres -= amount;
        return litres;
    }
    /// Status: nothing, or a refusal.
    cysokl::Status fill(i32 amount) {
        if (amount < 0) {
            ++refusals;
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "a tank is not filled with a negative amount");
        }
        litres += amount;
        return cysokl::Status::success();
    }
    /// Result<void>, const.
    cysokl::Result<void> check() const {
        if (litres == 0) {
            return cysokl::Status(cysokl::ErrorCode::InvalidState, "the tank is empty");
        }
        return cysokl::Result<void>();
    }
    /// Result of a type that is not a number.
    cysokl::Result<std::string> label(bool known) const {
        if (!known) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "the tank has no label");
        }
        return std::string("tank");
    }
    /// Static.
    static cysokl::Result<i32> half(i32 value) {
        if (value % 2 != 0) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "an odd number has no half");
        }
        return value / 2;
    }
    /// An ordinary method beside them: unchanged.
    i32 level() const { return litres; }
};

} // namespace

CYSIGYR_REFLECT(ResultTank, "methodresult.Tank") {
    type.method<&ResultTank::take>("take", {"amount"}).flags(MethodFlags::ScriptCallable);
    type.method<&ResultTank::fill>("fill", {"amount"}).flags(MethodFlags::ScriptCallable);
    type.method<&ResultTank::check>("check").flags(MethodFlags::ScriptCallable);
    type.method<&ResultTank::label>("label", {"known"}).flags(MethodFlags::ScriptCallable);
    type.method<&ResultTank::half>("half", {"value"}).flags(MethodFlags::ScriptCallable);
    type.method<&ResultTank::level>("level").flags(MethodFlags::ScriptCallable);
}

namespace {

cysokl::Result<Variant> call(const TypeMeta& type, const char* method, ResultTank& tank, const Variant* argument) {
    const MethodMeta* meta = type.findMethod(method);
    if (meta == nullptr) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "no such method");
    }
    return meta->invoke(AnyMutView::from(tank), cysokl::Span<const Variant>(argument, argument != nullptr ? 1u : 0u));
}

} // namespace

CYSIGYR_TEST(MethodResult_TheCallerReceivesTheValueNotTheResult) {
    const TypeMeta* type = TypeRegistry::global().findType("methodresult.Tank");
    CYSIGYR_REQUIRE(type != nullptr);
    ResultTank tank;

    const Variant three(i32{3});
    auto taken = call(*type, "take", tank, &three);
    CYSIGYR_REQUIRE(taken.ok());
    CYSIGYR_CHECK(taken.value().tryGet<i32>() == 7);
    CYSIGYR_CHECK(tank.litres == 7);

    auto filled = call(*type, "fill", tank, &three);
    CYSIGYR_REQUIRE(filled.ok());
    CYSIGYR_CHECK(filled.value().isVoid());
    CYSIGYR_CHECK(tank.litres == 10);

    auto checked = call(*type, "check", tank, nullptr);
    CYSIGYR_REQUIRE(checked.ok());
    CYSIGYR_CHECK(checked.value().isVoid());

    const Variant yes(true);
    auto label = call(*type, "label", tank, &yes);
    CYSIGYR_REQUIRE(label.ok());
    CYSIGYR_CHECK(label.value().tryGet<std::string>() == std::string("tank"));

    const Variant eight(i32{8});
    auto half = call(*type, "half", tank, &eight);
    CYSIGYR_REQUIRE(half.ok());
    CYSIGYR_CHECK(half.value().tryGet<i32>() == 4);

    auto level = call(*type, "level", tank, nullptr);
    CYSIGYR_REQUIRE(level.ok());
    CYSIGYR_CHECK(level.value().tryGet<i32>() == 10);
}

CYSIGYR_TEST(MethodResult_ARefusalIsTheFailureOfTheCall) {
    const TypeMeta* type = TypeRegistry::global().findType("methodresult.Tank");
    CYSIGYR_REQUIRE(type != nullptr);
    ResultTank tank;

    const Variant fifty(i32{50});
    auto taken = call(*type, "take", tank, &fifty);
    CYSIGYR_CHECK(taken.status().code() == cysokl::ErrorCode::OutOfRange);
    CYSIGYR_CHECK(std::string(taken.status().message()) == "the tank does not hold that much");
    CYSIGYR_CHECK(tank.litres == 10);

    const Variant minus(i32{-1});
    auto filled = call(*type, "fill", tank, &minus);
    CYSIGYR_CHECK(filled.status().code() == cysokl::ErrorCode::InvalidArgument);
    CYSIGYR_CHECK(tank.refusals == 2);

    tank.litres = 0;
    auto checked = call(*type, "check", tank, nullptr);
    CYSIGYR_CHECK(checked.status().code() == cysokl::ErrorCode::InvalidState);

    const Variant no(false);
    auto label = call(*type, "label", tank, &no);
    CYSIGYR_CHECK(label.status().code() == cysokl::ErrorCode::NotFound);

    const Variant seven(i32{7});
    auto half = call(*type, "half", tank, &seven);
    CYSIGYR_CHECK(half.status().code() == cysokl::ErrorCode::InvalidArgument);
}

CYSIGYR_TEST(MethodResult_TheDescriptionNamesWhatTheCallerReceives) {
    const TypeMeta* type = TypeRegistry::global().findType("methodresult.Tank");
    CYSIGYR_REQUIRE(type != nullptr);
    const MethodMeta* take = type->findMethod("take");
    const MethodMeta* fill = type->findMethod("fill");
    const MethodMeta* check = type->findMethod("check");
    const MethodMeta* label = type->findMethod("label");
    const MethodMeta* level = type->findMethod("level");
    CYSIGYR_REQUIRE(take != nullptr && fill != nullptr && check != nullptr && label != nullptr && level != nullptr);
    // An i32 for Result<i32>, as for the method that returns an i32; nothing for a Status.
    CYSIGYR_CHECK(take->returnTypeId == TypeId::of<i32>());
    CYSIGYR_CHECK(take->returnTypeId == level->returnTypeId);
    CYSIGYR_CHECK(fill->returnTypeId == TypeId::of<void>());
    CYSIGYR_CHECK(check->returnTypeId == TypeId::of<void>());
    CYSIGYR_CHECK(label->returnTypeId == TypeId::of<std::string>());
}

int main() {
    const GlobalRegistryScope registry;
    return cysigyr::test::runAll("CySigyr.MethodResultRegression");
}
