// CySigyr - CompileOutOffTest.cpp
// Jalon 2 proof of TOTAL COMPILE-OUT:
//   - Compiled with CYSIGYR_ENABLED=0
//   - Linked ONLY to CySigyr::Headers (NO CySigyr::Core, NO CySigyr::CAbi, NO runtime binary!)
//   - Uses verbatim CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM / CYSIGYR_EDITOR_META /
//     CYSIGYR_SERIALIZATION_META declarations from user gameplay code
//   - Proves 0 metadata tables, 0 runtime symbols referenced, 0 warnings under /W4 /WX.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/Macros.h"
#include "cysigyr/core/ScriptFunction.h"

#include <cstdio>

static_assert(CYSIGYR_ENABLED == 0, "CompileOutOffTest MUST be compiled with CYSIGYR_ENABLED=0");
static_assert(CYSIGYR_WITH_EDITOR_META == 0, "CYSIGYR_ENABLED=0 must disable editor meta");
static_assert(CYSIGYR_WITH_SCRIPT_BINDINGS == 0, "CYSIGYR_ENABLED=0 must disable script bindings");
static_assert(CYSIGYR_WITH_SERIALIZATION_META == 0, "CYSIGYR_ENABLED=0 must disable serialization meta");

using namespace cysigyr;

namespace {

enum class OffDamageType : i32 {
    None = 0,
    Kinetic = 1,
    Thermal = 2,
};

struct OffHealthComponent {
    f32 hp = 100.0f;
    OffDamageType lastType = OffDamageType::None;

    void takeDamage(f32 amount, OffDamageType kind) noexcept {
        hp -= amount;
        lastType = kind;
    }
};

} // namespace

CYSIGYR_REFLECT_ENUM(OffDamageType, "game.OffDamageType") {
    enumType.value("None", OffDamageType::None)
        .value("Kinetic", OffDamageType::Kinetic)
        .value("Thermal", OffDamageType::Thermal);
}

// Section 4.1 verbatim syntax — compiles completely away when CYSIGYR_ENABLED=0!
CYSIGYR_REFLECT(OffHealthComponent, "game.OffHealthComponent") {
    type.flags(TypeFlags::Component | TypeFlags::Scriptable)
        .editor(CYSIGYR_EDITOR_META("Combat", "Zero-overhead component when reflection is disabled"))
        .scriptAttribute("script.name", "OffScriptNameSentinel");
    type.field<&OffHealthComponent::hp>("hp", 1)
        .scriptAttribute("script.name", "OffScriptFieldSentinel")
        .editor(CYSIGYR_EDITOR_META("Health", "Current HP", 0.0f, 100.0f))
        .flags(FieldFlags::EditAnywhere | FieldFlags::ScriptReadWrite | FieldFlags::Replicated)
        .serialization(CYSIGYR_SERIALIZATION_META(1, 0, true));
    type.method<&OffHealthComponent::takeDamage>("takeDamage", {"amount", "kind"})
        .flags(MethodFlags::ScriptCallable | MethodFlags::ServerRpc);
}

int main() {
    // Pure C++ execution works identically without any CySigyr runtime linked.
    OffHealthComponent comp{};
    comp.takeDamage(25.0f, OffDamageType::Thermal);
    if (comp.hp != 75.0f || comp.lastType != OffDamageType::Thermal) {
        std::fprintf(stderr, "CompileOutOffTest failed: unexpected component state\n");
        return 1;
    }

    // ScriptFunction without CySigyr: a plain std::function wrapper, same call syntax and Result.
    const ScriptFunction<i32(i32)> twice = [](i32 v) { return v * 2; };
    if (!twice.isValid() || twice(21).valueOr(0) != 42 || ScriptFunction<void()>{}().ok()) {
        std::fprintf(stderr, "CompileOutOffTest failed: ScriptFunction fallback\n");
        return 1;
    }

    // Verify CYSIGYR_EDITOR_META / CYSIGYR_SERIALIZATION_META expand to empty tags.
    constexpr auto edTag = CYSIGYR_EDITOR_META("ShouldNotExist", "TooltipShouldNotExist", 0.0, 1.0);
    constexpr auto serTag = CYSIGYR_SERIALIZATION_META(1, 0, true);
    static_assert(std::is_same_v<decltype(edTag), const EmptyEditorMetaTag>);
    static_assert(std::is_same_v<decltype(serTag), const EmptySerializationMetaTag>);
    CY_UNUSED(edTag);
    CY_UNUSED(serTag);

    std::printf("[suite] CySigyr.CompileOutOffTest: PASS (CYSIGYR_ENABLED=0, CySigyr::Headers only)\n");
    return 0;
}
