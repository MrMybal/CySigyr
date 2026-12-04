// CySigyr - ScriptDebug.h
// Language-agnostic debugging contract (source line and nodal nodeId breakpoints, callstacks, diagnostics).
//
// Two models coexist:
//   - Blocking (legacy): the runtime calls IScriptDebugHook::onBreakpoint on the stopped thread and resumes with
//     the ScriptDebugAction it returns. Simple, but the debugger cannot inspect while the script is stopped.
//   - Asynchronous (DAP-shaped): used only when the runtime advertises ScriptRuntimeCapabilities::AsyncDebugging AND
//     the hook returns true from supportsAsyncStops(). The runtime parks the stopped thread, notifies onStopped, and
//     the debugger then inspects (IScriptRuntime::stackTrace / scopes / variables / evaluate) and resumes
//     (IScriptRuntime::debugResume) from any thread. ScriptDebugGate (ScriptDebugGate.h) implements the parking.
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

/// Runtime-local identifier of a script thread (coroutine, fiber, OS thread, ...). Unique within one runtime only:
/// a debugger addresses a thread with (runtimeName, ScriptThreadId).
using ScriptThreadId = u64;
/// "Every thread of the runtime" (debugPause, debugResume, ScriptDebugGate).
inline constexpr ScriptThreadId kAllScriptThreads = ~ScriptThreadId{0};

struct ScriptBreakpoint {
    std::string virtualPath;
    u32 line = 0;        ///< 1-based source line for text languages (0 if node-based).
    std::string nodeId;  ///< Node identifier for visual/nodal graph runtimes (empty for text languages).
    bool enabled = true;
    /// Debugger-chosen identifier, echoed in ScriptStopEvent::breakpointId and ScriptBreakpointStatus (0 = none).
    u32 id = 0;
    u32 column = 0;           ///< 1-based column, 0 = whole line (ScriptRuntimeCapabilities::Columns).
    std::string condition;    ///< Stop only when this expression is true (ConditionalBreakpoints).
    std::string hitCondition; ///< Stop only when the hit count satisfies this ("5", ">= 10", "% 3") (HitCounts).
    /// Non-empty: log this message (with {expression} interpolation) through onDiagnostic instead of stopping
    /// (LogPoints).
    std::string logMessage;
};

struct ScriptStackFrame {
    std::string functionName;
    std::string virtualPath;
    u32 line = 0;
    std::string nodeId;
    /// Runtime-unique frame identifier, valid while the thread stays stopped (scopes / evaluate). 0 = none.
    u64 frameId = 0;
    ScriptThreadId threadId = 0;
    u32 column = 0; ///< 1-based, 0 = unknown.
};

enum class ScriptStopReason : u8 {
    Breakpoint = 0,
    Step,
    Pause,
    Exception,
    Entry,
};

/// Notification of a stopped thread (asynchronous model). The views are valid during the onStopped call only.
struct ScriptStopEvent {
    std::string_view runtimeName;
    ScriptThreadId thread = 0;
    ScriptStopReason reason = ScriptStopReason::Breakpoint;
    u32 breakpointId = 0;     ///< ScriptBreakpoint::id of the breakpoint hit (Breakpoint), 0 otherwise.
    std::string_view message; ///< Exception text (Exception), empty otherwise.
};

struct ScriptDebugThread {
    ScriptThreadId id = 0;
    std::string name;
    bool stopped = false;
};

struct ScriptDebugScope {
    std::string name;            ///< "Locals", "Upvalues", "Globals", "Node inputs", ...
    u64 variablesReference = 0;  ///< Pass to IScriptRuntime::variables (0 = empty scope).
    bool expensive = false;      ///< The debugger should fetch it on demand only.
};

struct ScriptDebugVariable {
    std::string name;
    std::string value;           ///< Display text.
    std::string typeName;        ///< Canonical CySigyr type name when known, else the language's type name.
    u64 variablesReference = 0;  ///< Non-zero when the value has children (tables, structs, arrays).
};

/// Outcome of one breakpoint sent with IScriptRuntime::setSourceBreakpoints (same order as the request).
struct ScriptBreakpointStatus {
    u32 id = 0;
    bool verified = false; ///< Bound to executable code.
    u32 line = 0;          ///< Actual line (may move to the next executable line).
    u32 column = 0;
    std::string message;   ///< Why it is not verified, when it is not.
};

enum class ScriptExceptionBreakMode : u8 {
    Never = 0,
    Uncaught,
    All,
};

/// Hook implemented by CyngineEditor / DAP debugger / test harnesses to observe script execution.
class IScriptDebugHook {
public:
    virtual ~IScriptDebugHook() = default;

    /// Blocking model: invoked when execution hits a breakpoint or completes a debug step.
    virtual ScriptDebugAction onBreakpoint(std::string_view runtimeName, const ScriptStackFrame& topFrame,
                                           cysokl::Span<const ScriptStackFrame> callstack) noexcept = 0;

    /// Invoked for compiler/runtime warnings, errors, and print diagnostics.
    virtual void onDiagnostic(const ScriptDiagnostic& diagnostic) noexcept { CY_UNUSED(diagnostic); }

    /// Invoked whenever a script breaches its configured ScriptExecutionLimits.
    virtual void onLimitExceeded(std::string_view runtimeName, std::string_view reason) noexcept {
        CY_UNUSED(runtimeName);
        CY_UNUSED(reason);
    }

    /// True when this hook implements the asynchronous model (onStopped). A runtime with AsyncDebugging uses it
    /// only then; otherwise it keeps calling onBreakpoint.
    [[nodiscard]] virtual bool supportsAsyncStops() const noexcept { return false; }

    /// Asynchronous model: a thread stopped and stays parked until IScriptRuntime::debugResume. Called on the
    /// stopped thread; it must return quickly (post the event to the debugger, do not inspect here).
    virtual void onStopped(const ScriptStopEvent& event) noexcept { CY_UNUSED(event); }

    /// Asynchronous model: a parked thread resumed (debugResume, or Abort on shutdown).
    virtual void onContinued(std::string_view runtimeName, ScriptThreadId thread) noexcept {
        CY_UNUSED(runtimeName);
        CY_UNUSED(thread);
    }
};

} // namespace cysigyr
