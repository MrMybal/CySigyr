// CySigyr - ScriptDebug.h
// Language-agnostic debugging contract (source line and nodal nodeId breakpoints, callstacks, diagnostics).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"
#include "cysigyr/script/ScriptLimits.h"
#include "cysokl/containers/Span.h"

#include <string>
#include <string_view>

namespace cysigyr {

enum class ScriptDebugAction : u8 {
    Continue = 0,
    StepOver,
    StepInto,
    StepOut,
    Abort,
};

struct ScriptBreakpoint {
    std::string virtualPath;
    u32 line = 0;        ///< 1-based source line for text languages (0 if node-based).
    std::string nodeId;  ///< Node identifier for visual/nodal graph runtimes (empty for text languages).
    bool enabled = true;
};

struct ScriptStackFrame {
    std::string functionName;
    std::string virtualPath;
    u32 line = 0;
    std::string nodeId;
};

/// Hook implemented by CyngineEditor / DAP debugger / test harnesses to observe script execution.
class IScriptDebugHook {
public:
    virtual ~IScriptDebugHook() = default;

    /// Invoked when execution hits a breakpoint or completes a debug step.
    virtual ScriptDebugAction onBreakpoint(std::string_view runtimeName, const ScriptStackFrame& topFrame,
                                           cysokl::Span<const ScriptStackFrame> callstack) noexcept = 0;

    /// Invoked for compiler/runtime warnings, errors, and print diagnostics.
    virtual void onDiagnostic(const ScriptDiagnostic& diagnostic) noexcept { CY_UNUSED(diagnostic); }

    /// Invoked whenever a script breaches its configured ScriptExecutionLimits.
    virtual void onLimitExceeded(std::string_view runtimeName, std::string_view reason) noexcept {
        CY_UNUSED(runtimeName);
        CY_UNUSED(reason);
    }
};

} // namespace cysigyr
