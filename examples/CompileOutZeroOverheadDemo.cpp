// CySigyr Example - CompileOutZeroOverheadDemo.cpp
// Compiled with CYSIGYR_ENABLED=0 and linked ONLY to CySigyr::Headers (zero CySigyr::Core).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/Macros.h"

#include <cstdio>

using namespace cysigyr;

struct PureCppMovement {
    f32 x = 0.0f;
    f32 speed = 5.0f;
    void advance(f32 dt) noexcept { x += speed * dt; }
};

CYSIGYR_REFLECT(PureCppMovement, "demo.PureCppMovement") {
    type.field<&PureCppMovement::x>("x", 1)
        .editor(CYSIGYR_EDITOR_META("Transform", "Horizontal position"));
    type.field<&PureCppMovement::speed>("speed", 2)
        .flags(FieldFlags::EditAnywhere | FieldFlags::ScriptReadWrite);
    type.method<&PureCppMovement::advance>("advance", {"dt"})
        .flags(MethodFlags::ScriptCallable);
}

int main() {
    PureCppMovement mover{};
    mover.advance(2.0f);
    std::printf("CompileOutZeroOverheadDemo (CYSIGYR_ENABLED=%d): x=%.1f\n", CYSIGYR_ENABLED,
                static_cast<double>(mover.x));
    return mover.x == 10.0f ? 0 : 1;
}
