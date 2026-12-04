// CySigyr - ScriptLimits.h
// Sandbox execution quotas, diagnostics, and runtime telemetry for external scripting plugins.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"

#include <string>

namespace cysigyr {

/// Sandbox execution limits enforced by an IScriptRuntime implementation.
struct ScriptExecutionLimits {
    u64 maxInstructions = 1'000'000;          ///< Instruction budget per call/tick (0 = unlimited).
    usize maxMemoryBytes = 16 * 1024 * 1024;  ///< Heap memory ceiling in bytes (0 = unlimited).
    u32 maxCallDepth = 64;                    ///< Maximum recursion depth (0 = unlimited).
    u64 maxExecutionTimeUs = 10'000;          ///< Wall-clock budget in microseconds (0 = unlimited).
    bool allowFileIo = false;
    bool allowNetwork = false;
    bool allowNativeFfi = false;

    [[nodiscard]] static constexpr ScriptExecutionLimits sandboxed() noexcept {
        return ScriptExecutionLimits{};
    }

    [[nodiscard]] static constexpr ScriptExecutionLimits trustedGameplay() noexcept {
        ScriptExecutionLimits l{};
        l.maxInstructions = 10'000'000;
        l.maxMemoryBytes = 128 * 1024 * 1024;
        l.maxCallDepth = 256;
        l.maxExecutionTimeUs = 50'000;
        l.allowFileIo = false;
        l.allowNetwork = false;
        l.allowNativeFfi = false;
        return l;
    }

    [[nodiscard]] static constexpr ScriptExecutionLimits unlimited() noexcept {
        ScriptExecutionLimits l{};
        l.maxInstructions = 0;
        l.maxMemoryBytes = 0;
        l.maxCallDepth = 0;
        l.maxExecutionTimeUs = 0;
        l.allowFileIo = true;
        l.allowNetwork = true;
        l.allowNativeFfi = true;
        return l;
    }

    friend constexpr bool operator==(const ScriptExecutionLimits&, const ScriptExecutionLimits&) noexcept = default;
};

using ScriptLimits = ScriptExecutionLimits;

enum class ScriptDiagnosticSeverity : u8 {
    Info = 0,
    Warning,
    Error,
};

struct ScriptDiagnostic {
    ScriptDiagnosticSeverity severity = ScriptDiagnosticSeverity::Error;
    std::string runtimeName;
    std::string virtualPath;
    u32 line = 0;
    u32 column = 0;
    std::string nodeId; ///< Optional graph node identifier for visual/nodal scripting plugins.
    std::string message;
    /// End of the source range, 1-based and inclusive (0 = no range: the diagnostic points at line/column).
    /// Columns count UTF-8 code units of the line, like `column`.
    u32 endLine = 0;
    u32 endColumn = 0;
    /// Stable, runtime-qualified diagnostic code ("luau:E0012", "wasm:validate.type"), empty when the runtime has
    /// none. Lets an editor filter, document or suppress a diagnostic without parsing `message`.
    std::string code;
};

struct ScriptRuntimeStats {
    usize loadedModules = 0;
    usize allocatedMemoryBytes = 0;
    u64 totalInvocations = 0;
    u64 totalInstructionsExecuted = 0;
    u64 limitViolations = 0;
};

} // namespace cysigyr
