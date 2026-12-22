// CySigyr - ScriptDebugGate.h
// Optional helper for runtimes implementing the asynchronous debugging model (ScriptDebug.h): parks a stopped
// script thread, lets the debugger resume it from any thread, and runs inspection requests ON the parked thread
// (most VMs - Luau, AngelScript, Mono - only allow inspecting a stopped coroutine from the thread that runs it).
//
//   On the script thread, at a breakpoint:
//       const ScriptDebugAction action = gate.park(threadId, [&] { hook->onStopped(event); });
//   From the debugger thread:
//       runtime.stackTrace(...)  ->  gate.runOnStoppedThread(threadId, [&] { frames = collectFrames(); });
//       runtime.debugResume(threadId, ScriptDebugAction::StepOver)  ->  gate.resume(threadId, action);
//   At safe points (cheap relaxed atomic load when no pause is pending):
//       if (gate.consumePauseRequest(threadId)) { ... stop with ScriptStopReason::Pause ... }
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"
#include "cysigyr/core/Version.h"
#include "cysigyr/script/ScriptDebug.h"
#include "cysokl/types/Delegate.h"
#include "cysokl/types/Status.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <vector>

namespace cysigyr {

class CYSIGYR_VISIBLE_CLASS ScriptDebugGate {
public:
    ScriptDebugGate() = default;
    CY_NON_COPYABLE_NON_MOVABLE(ScriptDebugGate);
    CYSIGYR_SCRIPT_API ~ScriptDebugGate();

    /// Script thread: registers `thread` as stopped, calls `onParked` (notify the debugger there: a resume issued
    /// from inside it is not lost), then blocks, running posted inspection tasks, until resume() or close().
    /// Returns the resume action (Abort when the gate is closed, immediately if it already is).
    [[nodiscard]] CYSIGYR_SCRIPT_API ScriptDebugAction park(ScriptThreadId thread,
                                                            cysokl::FunctionRef<void()> onParked = {});

    /// Any thread: resumes a parked thread (or every one, kAllScriptThreads). NotFound when none is parked.
    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Status resume(ScriptThreadId thread, ScriptDebugAction action);

    /// Any thread: runs `task` on the parked `thread` and waits for it. Runs inline when called from the parked
    /// thread itself (from onParked, or from a task). NotFound when `thread` is not parked; Cancelled when the
    /// thread resumed or the gate closed before running the task.
    [[nodiscard]] CYSIGYR_SCRIPT_API cysokl::Status runOnStoppedThread(ScriptThreadId thread,
                                                                       cysokl::FunctionRef<void()> task);

    /// Any thread: asks `thread` to stop at its next safe point. kAllScriptThreads: the first thread of the runtime
    /// that reaches a safe point stops (the runtime then parks or reports the others as it sees fit).
    CYSIGYR_SCRIPT_API void requestPause(ScriptThreadId thread);

    /// Script thread, at safe points: true once per pending pause request for `thread` (or for every thread).
    [[nodiscard]] bool consumePauseRequest(ScriptThreadId thread) {
        if (CY_LIKELY(!pausePending_.load(std::memory_order_relaxed))) {
            return false;
        }
        return consumePauseRequestSlow(thread);
    }

    [[nodiscard]] CYSIGYR_SCRIPT_API bool isStopped(ScriptThreadId thread) const;
    [[nodiscard]] CYSIGYR_SCRIPT_API usize stoppedCount() const;
    /// Snapshot of the parked threads.
    [[nodiscard]] CYSIGYR_SCRIPT_API std::vector<ScriptThreadId> stoppedThreads() const;

    /// Releases every parked thread with Abort, waits for them to leave the gate, and makes park() return Abort at
    /// once (runtime shutdown, debugger detached). Pending tasks are cancelled.
    /// Never from a thread the gate holds (onParked, an inspection task), nor the destructor: it would wait for
    /// itself, and what the caller destroys next is still in use further up its stack. That is a programming error:
    /// it panics (CY_PANIC). There, call resume(kAllScriptThreads, ScriptDebugAction::Abort), then close() from
    /// another thread.
    CYSIGYR_SCRIPT_API void close();
    /// Accepts parks again after close().
    CYSIGYR_SCRIPT_API void reopen();
    [[nodiscard]] CYSIGYR_SCRIPT_API bool isClosed() const;

private:
    struct Parked;
    struct Request;

    [[nodiscard]] CYSIGYR_SCRIPT_API bool consumePauseRequestSlow(ScriptThreadId thread);
    Parked* findLocked(ScriptThreadId thread) const noexcept;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<Parked*> parked_;               ///< Owned by the park() frames (stack), never by the gate.
    std::vector<ScriptThreadId> pauseRequests_;
    std::atomic<bool> pausePending_{false};
    u64 serial_ = 0;
    bool closed_ = false;
};

} // namespace cysigyr
