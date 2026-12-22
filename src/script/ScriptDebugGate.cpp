// CySigyr - ScriptDebugGate.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/script/ScriptDebugGate.h"

#include "cysokl/diag/Assert.h"

#include "../core/Trace.h"

#include <algorithm>
#include <thread>

namespace cysigyr {

/// An inspection task posted by runOnStoppedThread: lives on the poster's stack until done or cancelled.
struct ScriptDebugGate::Request {
    cysokl::FunctionRef<void()> task;
    bool done = false;
    bool cancelled = false;
};

/// A parked thread: lives on the park() frame.
struct ScriptDebugGate::Parked {
    ScriptThreadId thread = 0;
    std::thread::id osThread;
    u64 serial = 0;
    bool resumed = false;
    ScriptDebugAction action = ScriptDebugAction::Continue;
    Request* request = nullptr;
};

ScriptDebugGate::~ScriptDebugGate() { close(); }

ScriptDebugGate::Parked* ScriptDebugGate::findLocked(ScriptThreadId thread) const noexcept {
    for (Parked* p : parked_) {
        if (p->thread == thread) {
            return p;
        }
    }
    return nullptr;
}

ScriptDebugAction ScriptDebugGate::park(ScriptThreadId thread, cysokl::FunctionRef<void()> onParked) {
    // The whole stop, inspection tasks included: the time a debugger held this script thread.
    CYSIGYR_TRACE_SCOPE("CySigyr/Debug/Parked");
    Parked self{};
    self.thread = thread;
    self.osThread = std::this_thread::get_id();
    {
        std::lock_guard lock(mutex_);
        if (closed_) {
            return ScriptDebugAction::Abort;
        }
        self.serial = ++serial_;
        parked_.push_back(&self);
    }
    if (onParked) {
        onParked();
    }

    std::unique_lock lock(mutex_);
    for (;;) {
        if (self.request != nullptr && !self.resumed && !closed_) {
            Request* request = self.request;
            lock.unlock();
            try {
                request->task();
            } catch (...) {
                // An inspection task must not unwind through the parked script frame.
            }
            lock.lock();
            request->done = true;
            self.request = nullptr;
            cv_.notify_all();
            continue;
        }
        if (self.resumed || closed_) {
            break;
        }
        cv_.wait(lock);
    }
    parked_.erase(std::find(parked_.begin(), parked_.end(), &self));
    if (self.request != nullptr) {
        self.request->cancelled = true;
        self.request = nullptr;
    }
    cv_.notify_all();
    return self.resumed ? self.action : ScriptDebugAction::Abort;
}

cysokl::Status ScriptDebugGate::resume(ScriptThreadId thread, ScriptDebugAction action) {
    std::lock_guard lock(mutex_);
    bool any = false;
    for (Parked* p : parked_) {
        if ((thread == kAllScriptThreads || p->thread == thread) && !p->resumed) {
            p->resumed = true;
            p->action = action;
            any = true;
        }
    }
    if (!any) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Script thread is not stopped");
    }
    cv_.notify_all();
    return cysokl::Status::success();
}

cysokl::Status ScriptDebugGate::runOnStoppedThread(ScriptThreadId thread, cysokl::FunctionRef<void()> task) {
    if (!task) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Empty inspection task");
    }
    std::unique_lock lock(mutex_);
    Parked* p = findLocked(thread);
    if (p == nullptr || p->resumed) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Script thread is not stopped");
    }
    if (p->osThread == std::this_thread::get_id()) {
        lock.unlock();
        task(); // already on the parked thread (onParked, or a task posting another one)
        return cysokl::Status::success();
    }
    const u64 serial = p->serial;
    const auto stillParked = [&]() noexcept {
        p = findLocked(thread);
        return p != nullptr && p->serial == serial && !p->resumed && !closed_;
    };
    // One task at a time per thread.
    cv_.wait(lock, [&] { return !stillParked() || p->request == nullptr; });
    if (!stillParked()) {
        return cysokl::Status(cysokl::ErrorCode::Cancelled, "Script thread resumed before the inspection ran");
    }
    Request request{task};
    p->request = &request;
    cv_.notify_all();
    cv_.wait(lock, [&] { return request.done || request.cancelled; });
    return request.done ? cysokl::Status::success()
                        : cysokl::Status(cysokl::ErrorCode::Cancelled, "Script thread resumed before the inspection ran");
}

void ScriptDebugGate::requestPause(ScriptThreadId thread) {
    std::lock_guard lock(mutex_);
    if (std::find(pauseRequests_.begin(), pauseRequests_.end(), thread) == pauseRequests_.end()) {
        pauseRequests_.push_back(thread);
    }
    pausePending_.store(true, std::memory_order_relaxed);
}

bool ScriptDebugGate::consumePauseRequestSlow(ScriptThreadId thread) {
    std::lock_guard lock(mutex_);
    auto it = std::find(pauseRequests_.begin(), pauseRequests_.end(), thread);
    if (it == pauseRequests_.end()) {
        it = std::find(pauseRequests_.begin(), pauseRequests_.end(), kAllScriptThreads);
    }
    if (it == pauseRequests_.end()) {
        return false;
    }
    pauseRequests_.erase(it);
    pausePending_.store(!pauseRequests_.empty(), std::memory_order_relaxed);
    return true;
}

bool ScriptDebugGate::isStopped(ScriptThreadId thread) const {
    std::lock_guard lock(mutex_);
    const Parked* p = findLocked(thread);
    return p != nullptr && !p->resumed;
}

usize ScriptDebugGate::stoppedCount() const {
    std::lock_guard lock(mutex_);
    return static_cast<usize>(std::count_if(parked_.begin(), parked_.end(), [](const Parked* p) { return !p->resumed; }));
}

std::vector<ScriptThreadId> ScriptDebugGate::stoppedThreads() const {
    std::lock_guard lock(mutex_);
    std::vector<ScriptThreadId> out;
    for (const Parked* p : parked_) {
        if (!p->resumed) {
            out.push_back(p->thread);
        }
    }
    return out;
}

void ScriptDebugGate::close() {
    std::unique_lock lock(mutex_);
    const auto self = std::this_thread::get_id();
    if (std::any_of(parked_.begin(), parked_.end(), [&](const Parked* p) { return p->osThread == self; })) {
        lock.unlock(); // the crash handler may use the gate
        CY_PANIC("ScriptDebugGate::close() called from a script thread the gate holds: it would wait for itself. "
                 "There, call resume(kAllScriptThreads, ScriptDebugAction::Abort); close() from another thread.");
    }
    closed_ = true;
    for (Parked* p : parked_) {
        if (!p->resumed) {
            p->resumed = true;
            p->action = ScriptDebugAction::Abort;
        }
    }
    pauseRequests_.clear();
    pausePending_.store(false, std::memory_order_relaxed);
    cv_.notify_all();
    // Wait for the parked frames to leave: they point into this gate.
    cv_.wait(lock, [&] { return parked_.empty(); });
}

void ScriptDebugGate::reopen() {
    std::lock_guard lock(mutex_);
    closed_ = false;
}

bool ScriptDebugGate::isClosed() const {
    std::lock_guard lock(mutex_);
    return closed_;
}

} // namespace cysigyr
