// CySigyr - ScriptExtensionsRegression.cpp
// 0.2 script contract additions, exercised through mock runtimes:
//   - execution contexts: per-context limits forwarded to runtimes (now and on registration), exports and callables
//     running under the limits of their module's context, NotSupported from runtimes without contexts;
//   - callables created by a runtime and invalidated when their script unloads;
//   - diagnostics with a range and a code;
//   - asynchronous debugging: a script thread parked by ScriptDebugGate, inspected from the debugger thread
//     (stackTrace / scopes / variables / evaluate run ON the parked thread), resumed, paused, aborted on close;
//   - ScriptHost routing of setSourceBreakpoints / setExceptionBreakMode.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace cysigyr;

namespace {

ScriptLoadRequest loadRequest(std::string_view path, std::string_view payload,
                              ScriptContextId context = kDefaultScriptContext) {
    ScriptLoadRequest r;
    r.virtualPath = path;
    r.payload = cysokl::toBytes(payload);
    r.context = context;
    return r;
}

ScriptLimits budget(u64 maxInstructions) {
    ScriptLimits limits = ScriptLimits::sandboxed();
    limits.maxInstructions = maxInstructions;
    return limits;
}

/// Debugger side: records the asynchronous notifications and lets the test wait for a stop.
struct AsyncHook final : IScriptDebugHook {
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<ScriptStopReason> reasons;
    std::vector<u32> breakpointIds;
    std::vector<ScriptThreadId> stoppedThreads;
    u32 continued = 0;
    std::vector<ScriptDiagnostic> diagnostics;

    ScriptDebugAction onBreakpoint(std::string_view, const ScriptStackFrame&,
                                   cysokl::Span<const ScriptStackFrame>) noexcept override {
        return ScriptDebugAction::Continue;
    }

    void onDiagnostic(const ScriptDiagnostic& diagnostic) noexcept override {
        std::lock_guard lock(mutex);
        diagnostics.push_back(diagnostic);
    }

    bool supportsAsyncStops() const noexcept override { return true; }

    void onStopped(const ScriptStopEvent& event) noexcept override {
        std::lock_guard lock(mutex);
        reasons.push_back(event.reason);
        breakpointIds.push_back(event.breakpointId);
        stoppedThreads.push_back(event.thread);
        cv.notify_all();
    }

    void onContinued(std::string_view, ScriptThreadId) noexcept override {
        std::lock_guard lock(mutex);
        ++continued;
    }

    bool waitForStops(usize count) {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, std::chrono::seconds(10), [&] { return reasons.size() >= count; });
    }
};

/// Runtime with execution contexts and asynchronous debugging (a Luau / AngelScript plugin in miniature).
class AsyncRuntime final : public IScriptRuntime {
public:
    std::string_view runtimeName() const noexcept override { return "mock-async"; }
    std::string_view fileExtension() const noexcept override { return ".amock"; }

    ScriptRuntimeCapabilities capabilities() const noexcept override {
        return ScriptRuntimeCapabilities::HotReload | ScriptRuntimeCapabilities::ExecutionContexts |
               ScriptRuntimeCapabilities::AsyncDebugging | ScriptRuntimeCapabilities::Pause |
               ScriptRuntimeCapabilities::Evaluate | ScriptRuntimeCapabilities::Variables |
               ScriptRuntimeCapabilities::ExceptionBreakpoints | ScriptRuntimeCapabilities::Columns;
    }

    cysokl::Status initialize(TypeRegistry&) override { return cysokl::Status::success(); }

    void shutdown() noexcept override {
        gate.close();
        for (auto& [handle, module] : modules_) {
            invalidateCallables(module);
        }
        modules_.clear();
    }

    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest& request) override {
        if (cysokl::toStringView(request.payload) == "bad") {
            if (hook_ != nullptr) {
                ScriptDiagnostic d;
                d.severity = ScriptDiagnosticSeverity::Error;
                d.virtualPath = std::string(request.virtualPath);
                d.line = 2;
                d.column = 4;
                d.endLine = 2;
                d.endColumn = 9;
                d.code = "E0042";
                d.message = "unexpected token";
                hook_->onDiagnostic(d);
            }
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Syntax error");
        }
        const ScriptModuleHandle h(nextHandle_++);
        Module module;
        module.path = std::string(request.virtualPath);
        module.context = request.context;
        modules_.emplace(h.value(), std::move(module));
        return h;
    }

    cysokl::Status hotReloadScript(ScriptModuleHandle handle, const ScriptLoadRequest& request) override {
        auto it = modules_.find(handle.value());
        if (it == modules_.end()) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Module not found");
        }
        invalidateCallables(it->second); // closures of the old code die with it
        it->second.context = request.context;
        return cysokl::Status::success();
    }

    cysokl::Status unloadScript(ScriptModuleHandle handle) override {
        auto it = modules_.find(handle.value());
        if (it == modules_.end()) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Module not found");
        }
        invalidateCallables(it->second);
        modules_.erase(it);
        return cysokl::Status::success();
    }

    void tick(f32) override {}

    cysokl::Result<Variant> invokeExport(ScriptModuleHandle handle, std::string_view exportName,
                                         cysokl::Span<const Variant> args) override {
        auto it = modules_.find(handle.value());
        if (it == modules_.end()) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Module not loaded");
        }
        Module& module = it->second;
        if (exportName == "budget") {
            return Variant(limitsFor(module.context).maxInstructions);
        }
        if (exportName == "makeCallback") {
            auto* target = new CallbackTarget{this, module.context};
            auto made = ScriptCallable::create(kCallbackOps, target);
            if (made.failed()) {
                return made.status();
            }
            module.callables.push_back(made.value());
            return Variant(std::move(made).value());
        }
        if (exportName == "run") {
            const ScriptThreadId thread = args.size() > 0 ? args[0].extract<u32>().valueOr(1) : 1;
            if (gate.consumePauseRequest(thread)) {
                if (stop(thread, ScriptStopReason::Pause, 0) == ScriptDebugAction::Abort) {
                    return cysokl::Status(cysokl::ErrorCode::Cancelled, "Aborted by the debugger");
                }
            }
            const auto bps = breakpoints_.find(module.path);
            if (bps != breakpoints_.end()) {
                for (const ScriptBreakpoint& bp : bps->second) {
                    if (bp.enabled && bp.line == 3 &&
                        stop(thread, ScriptStopReason::Breakpoint, bp.id) == ScriptDebugAction::Abort) {
                        return cysokl::Status(cysokl::ErrorCode::Cancelled, "Aborted by the debugger");
                    }
                }
            }
            return Variant(i32{42});
        }
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Unknown export");
    }

    void setLimits(const ScriptLimits& limits) noexcept override {
        std::lock_guard lock(limitsMutex_);
        defaultLimits_ = limits;
    }
    void setContextLimits(ScriptContextId context, const ScriptLimits& limits) override {
        if (context == kDefaultScriptContext) {
            setLimits(limits);
            return;
        }
        std::lock_guard lock(limitsMutex_);
        contextLimits_[context] = limits;
    }
    void clearContextLimits(ScriptContextId context) noexcept override {
        std::lock_guard lock(limitsMutex_);
        contextLimits_.erase(context);
    }

    void setDebugHook(IScriptDebugHook* hook) noexcept override { hook_ = hook; }
    void onModuleUnregistered(ModuleId) noexcept override {}
    ScriptRuntimeStats stats() const noexcept override { return {}; }

    // --- Asynchronous debugging ---------------------------------------------------------------------------
    cysokl::Status debugResume(ScriptThreadId thread, ScriptDebugAction action) override {
        return gate.resume(thread, action);
    }
    cysokl::Status debugPause(ScriptThreadId thread) override {
        gate.requestPause(thread);
        return cysokl::Status::success();
    }
    cysokl::Result<std::vector<ScriptDebugThread>> debugThreads() override {
        std::vector<ScriptDebugThread> out;
        for (const ScriptThreadId id : gate.stoppedThreads()) {
            ScriptDebugThread t;
            t.id = id;
            t.name = "script-" + std::to_string(id);
            t.stopped = true;
            out.push_back(std::move(t));
        }
        return out;
    }
    cysokl::Result<std::vector<ScriptStackFrame>> stackTrace(ScriptThreadId thread, u32, u32) override {
        std::vector<ScriptStackFrame> frames;
        CY_TRY(gate.runOnStoppedThread(thread, [&] {
            inspectedOnScriptThread = std::this_thread::get_id() == scriptThread_;
            ScriptStackFrame frame;
            frame.functionName = "run";
            frame.virtualPath = "game/ai.amock";
            frame.line = 3;
            frame.column = 5;
            frame.frameId = 100 + thread;
            frame.threadId = thread;
            frames.push_back(std::move(frame));
        }));
        return frames;
    }
    cysokl::Result<std::vector<ScriptDebugScope>> scopes(u64 frameId) override {
        std::vector<ScriptDebugScope> out;
        ScriptDebugScope locals;
        locals.name = "Locals";
        locals.variablesReference = frameId * 10;
        out.push_back(std::move(locals));
        return out;
    }
    cysokl::Result<std::vector<ScriptDebugVariable>> variables(u64 variablesReference, u32, u32) override {
        std::vector<ScriptDebugVariable> out;
        ScriptDebugVariable hp;
        hp.name = "hp";
        hp.value = std::to_string(variablesReference);
        hp.typeName = "f32";
        out.push_back(std::move(hp));
        return out;
    }
    cysokl::Result<ScriptDebugVariable> evaluate(u64 frameId, std::string_view expression) override {
        ScriptDebugVariable result;
        const ScriptThreadId thread = static_cast<ScriptThreadId>(frameId - 100);
        CY_TRY(gate.runOnStoppedThread(thread, [&] {
            result.name = std::string(expression);
            result.value = std::this_thread::get_id() == scriptThread_ ? "42" : "wrong thread";
            result.typeName = "i32";
        }));
        return result;
    }
    cysokl::Result<std::vector<ScriptBreakpointStatus>> setSourceBreakpoints(
        std::string_view virtualPath, cysokl::Span<const ScriptBreakpoint> breakpoints) override {
        std::vector<ScriptBreakpointStatus> out;
        auto& stored = breakpoints_[std::string(virtualPath)];
        stored.assign(breakpoints.begin(), breakpoints.end());
        for (const ScriptBreakpoint& bp : breakpoints) {
            ScriptBreakpointStatus status;
            status.id = bp.id;
            status.verified = bp.line > 0;
            status.line = bp.line;
            status.column = bp.column;
            if (!status.verified) {
                status.message = "no executable code";
            }
            out.push_back(std::move(status));
        }
        return out;
    }
    cysokl::Status setExceptionBreakMode(ScriptExceptionBreakMode mode) override {
        exceptionMode = mode;
        return cysokl::Status::success();
    }

    ScriptDebugGate gate;
    bool inspectedOnScriptThread = false;
    ScriptExceptionBreakMode exceptionMode = ScriptExceptionBreakMode::Never;

private:
    struct Module {
        std::string path;
        ScriptContextId context = kDefaultScriptContext;
        std::vector<ScriptCallable> callables;
    };

    struct CallbackTarget {
        AsyncRuntime* runtime;
        ScriptContextId context;
    };

    static cysokl::Result<Variant> callCallback(void* target, cysokl::Span<const Variant>) noexcept {
        const auto* t = static_cast<const CallbackTarget*>(target);
        // A callable runs under the limits of the context of the module that created it.
        return Variant(t->runtime->limitsFor(t->context).maxInstructions);
    }
    static void destroyCallback(void* target) noexcept { delete static_cast<CallbackTarget*>(target); }
    static std::string_view describeCallback(const void*) noexcept { return "mock-async callback"; }

    static constexpr ScriptCallableOps kCallbackOps{&callCallback, &destroyCallback, &describeCallback};

    static void invalidateCallables(Module& module) noexcept {
        for (const ScriptCallable& c : module.callables) {
            c.invalidate();
        }
        module.callables.clear();
    }

    ScriptLimits limitsFor(ScriptContextId context) const {
        std::lock_guard lock(limitsMutex_);
        const auto it = contextLimits_.find(context);
        return it != contextLimits_.end() ? it->second : defaultLimits_;
    }

    ScriptDebugAction stop(ScriptThreadId thread, ScriptStopReason reason, u32 breakpointId) {
        if (hook_ == nullptr || !hook_->supportsAsyncStops()) {
            return ScriptDebugAction::Continue;
        }
        scriptThread_ = std::this_thread::get_id();
        const ScriptDebugAction action = gate.park(thread, [&] {
            ScriptStopEvent event;
            event.runtimeName = runtimeName();
            event.thread = thread;
            event.reason = reason;
            event.breakpointId = breakpointId;
            hook_->onStopped(event);
        });
        hook_->onContinued(runtimeName(), thread);
        return action;
    }

    mutable std::mutex limitsMutex_;
    ScriptLimits defaultLimits_{};
    std::unordered_map<ScriptContextId, ScriptLimits> contextLimits_;
    IScriptDebugHook* hook_ = nullptr;
    std::unordered_map<std::string, std::vector<ScriptBreakpoint>> breakpoints_;
    std::unordered_map<u64, Module> modules_;
    u64 nextHandle_ = 1;
    std::thread::id scriptThread_{};
};

/// A 0.1-style runtime: no contexts, no asynchronous debugging (every new virtual keeps its default).
class LegacyRuntime final : public IScriptRuntime {
public:
    std::string_view runtimeName() const noexcept override { return "mock-legacy"; }
    std::string_view fileExtension() const noexcept override { return ".lmock"; }
    ScriptRuntimeCapabilities capabilities() const noexcept override { return ScriptRuntimeCapabilities::HotReload; }
    cysokl::Status initialize(TypeRegistry&) override { return cysokl::Status::success(); }
    void shutdown() noexcept override {}
    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest&) override {
        return ScriptModuleHandle(nextHandle_++);
    }
    cysokl::Status hotReloadScript(ScriptModuleHandle, const ScriptLoadRequest&) override {
        return cysokl::Status::success();
    }
    cysokl::Status unloadScript(ScriptModuleHandle) override { return cysokl::Status::success(); }
    void tick(f32) override {}
    cysokl::Result<Variant> invokeExport(ScriptModuleHandle, std::string_view, cysokl::Span<const Variant>) override {
        return Variant(limits.maxInstructions);
    }
    void setLimits(const ScriptLimits& l) noexcept override { limits = l; }
    void setDebugHook(IScriptDebugHook*) noexcept override {}
    void onModuleUnregistered(ModuleId) noexcept override {}
    ScriptRuntimeStats stats() const noexcept override { return {}; }

    ScriptLimits limits{};

private:
    u64 nextHandle_ = 1;
};

u64 budgetOf(ScriptHost& host, HostScriptHandle handle) {
    auto r = host.invokeExport(handle, "budget");
    return r.ok() ? r.value().extract<u64>().valueOr(0) : 0;
}

} // namespace

CYSIGYR_TEST(ExecutionContextsCarryTheirOwnLimits) {
    TypeRegistry reg;
    ScriptHost host;
    CYSIGYR_REQUIRE(host.initialize(reg).ok());
    host.setLimits(budget(1000));
    host.setContextLimits(7, budget(50)); // before the runtime exists: forwarded on registration

    auto asyncRt = std::make_unique<AsyncRuntime>();
    auto legacyRt = std::make_unique<LegacyRuntime>();
    LegacyRuntime* legacy = legacyRt.get();
    CYSIGYR_REQUIRE(host.registerRuntime(std::move(asyncRt)).ok());
    CYSIGYR_REQUIRE(host.registerRuntime(std::move(legacyRt)).ok());

    auto modded = host.loadScriptAuto(loadRequest("mods/a.amock", "ok", 7));
    auto gameplay = host.loadScriptAuto(loadRequest("game/b.amock", "ok"));
    auto noLimits = host.loadScriptAuto(loadRequest("mods/c.amock", "ok", 9));
    CYSIGYR_REQUIRE(modded.ok() && gameplay.ok() && noLimits.ok());
    CYSIGYR_CHECK(budgetOf(host, modded.value()) == 50);
    CYSIGYR_CHECK(budgetOf(host, gameplay.value()) == 1000);
    CYSIGYR_CHECK(budgetOf(host, noLimits.value()) == 1000); // falls back to the default context

    host.setContextLimits(9, budget(75));
    CYSIGYR_CHECK(host.hasContextLimits(9));
    CYSIGYR_CHECK(host.contextLimits(9).maxInstructions == 75);
    CYSIGYR_CHECK(budgetOf(host, noLimits.value()) == 75);
    host.clearContextLimits(9);
    CYSIGYR_CHECK(!host.hasContextLimits(9));
    CYSIGYR_CHECK(host.contextLimits(9).maxInstructions == 1000);
    CYSIGYR_CHECK(budgetOf(host, noLimits.value()) == 1000);

    // The default context is setLimits.
    host.setContextLimits(kDefaultScriptContext, budget(2000));
    CYSIGYR_CHECK(budgetOf(host, gameplay.value()) == 2000);
    CYSIGYR_CHECK(legacy->limits.maxInstructions == 2000);

    // A runtime without contexts refuses any other context rather than granting it the default limits.
    CYSIGYR_CHECK(host.loadScriptAuto(loadRequest("mods/d.lmock", "ok", 7)).code() == cysokl::ErrorCode::NotSupported);
    auto legacyModule = host.loadScriptAuto(loadRequest("game/d.lmock", "ok"));
    CYSIGYR_REQUIRE(legacyModule.ok());
    CYSIGYR_CHECK(host.hotReloadScript(legacyModule.value(), loadRequest("game/d.lmock", "ok", 7)).code() ==
                  cysokl::ErrorCode::NotSupported);
    CYSIGYR_CHECK(host.hotReloadScript(legacyModule.value(), loadRequest("game/d.lmock", "ok")).ok());

    // Default IScriptRuntime::setContextLimits: the default context goes to setLimits, the others are ignored.
    IScriptRuntime& legacyBase = *legacy;
    legacyBase.setContextLimits(kDefaultScriptContext, budget(3));
    CYSIGYR_CHECK(legacy->limits.maxInstructions == 3);
    legacyBase.setContextLimits(4, budget(4));
    CYSIGYR_CHECK(legacy->limits.maxInstructions == 3);

    host.shutdown();
}

CYSIGYR_TEST(RuntimeCallablesRunInTheirContextAndDieWithTheirScript) {
    TypeRegistry reg;
    ScriptHost host;
    CYSIGYR_REQUIRE(host.initialize(reg).ok());
    host.setLimits(budget(1000));
    host.setContextLimits(7, budget(50));
    CYSIGYR_REQUIRE(host.registerRuntime(std::make_unique<AsyncRuntime>()).ok());

    auto modded = host.loadScriptAuto(loadRequest("mods/a.amock", "ok", 7));
    CYSIGYR_REQUIRE(modded.ok());
    auto made = host.invokeExport(modded.value(), "makeCallback");
    CYSIGYR_REQUIRE(made.ok() && made.value().kind() == VariantKind::Callable);
    const ScriptCallable callback = *made.value().tryGet<ScriptCallable>();
    CYSIGYR_CHECK(callback.describe() == "mock-async callback");

    // Called from C++ (outside any script): still the creator's context limits.
    auto r = callback.call({});
    CYSIGYR_CHECK(r.ok() && r.value().extract<u64>().valueOr(0) == 50);
    ScriptFunction<u64()> typed(callback);
    CYSIGYR_CHECK(typed().valueOr(0) == 50);

    // Hot reload invalidates the closures of the old code; unloading too.
    CYSIGYR_CHECK(host.hotReloadScript(modded.value(), loadRequest("mods/a.amock", "ok", 7)).ok());
    CYSIGYR_CHECK(!callback.isValid());
    CYSIGYR_CHECK(callback.call({}).code() == cysokl::ErrorCode::InvalidState);
    CYSIGYR_CHECK(typed().code() == cysokl::ErrorCode::InvalidState);

    auto made2 = host.invokeExport(modded.value(), "makeCallback");
    CYSIGYR_REQUIRE(made2.ok());
    const Variant kept = made2.value();
    CYSIGYR_CHECK(host.unloadScript(modded.value()).ok());
    CYSIGYR_CHECK(kept.tryGet<ScriptCallable>()->call({}).code() == cysokl::ErrorCode::InvalidState);

    // Shutdown invalidates whatever is left.
    auto other = host.loadScriptAuto(loadRequest("game/b.amock", "ok"));
    CYSIGYR_REQUIRE(other.ok());
    auto made3 = host.invokeExport(other.value(), "makeCallback");
    CYSIGYR_REQUIRE(made3.ok());
    const ScriptCallable survivor = *made3.value().tryGet<ScriptCallable>();
    host.shutdown();
    CYSIGYR_CHECK(!survivor.isValid());
}

CYSIGYR_TEST(DiagnosticsCarryARangeAndACode) {
    TypeRegistry reg;
    ScriptHost host;
    CYSIGYR_REQUIRE(host.initialize(reg).ok());
    AsyncHook hook;
    host.setDebugHook(&hook);
    CYSIGYR_REQUIRE(host.registerRuntime(std::make_unique<AsyncRuntime>()).ok());

    CYSIGYR_CHECK(host.loadScriptAuto(loadRequest("game/broken.amock", "bad")).failed());
    CYSIGYR_REQUIRE(hook.diagnostics.size() == 1);
    const ScriptDiagnostic& d = hook.diagnostics[0];
    CYSIGYR_CHECK(d.line == 2 && d.column == 4);
    CYSIGYR_CHECK(d.endLine == 2 && d.endColumn == 9);
    CYSIGYR_CHECK(d.code == "E0042");

    // Defaults: an empty range and no code (a 0.1 runtime filling only the old fields).
    const ScriptDiagnostic blank{};
    CYSIGYR_CHECK(blank.endLine == 0 && blank.endColumn == 0 && blank.code.empty());
    host.shutdown();
}

CYSIGYR_TEST(AsyncDebuggingParksInspectsAndResumes) {
    TypeRegistry reg;
    ScriptHost host;
    CYSIGYR_REQUIRE(host.initialize(reg).ok());
    AsyncHook hook;
    host.setDebugHook(&hook);
    host.setExceptionBreakMode(ScriptExceptionBreakMode::Uncaught); // before registration: forwarded on it
    auto runtimePtr = std::make_unique<AsyncRuntime>();
    AsyncRuntime* runtime = runtimePtr.get();
    CYSIGYR_REQUIRE(host.registerRuntime(std::move(runtimePtr)).ok());
    CYSIGYR_REQUIRE(host.registerRuntime(std::make_unique<LegacyRuntime>()).ok());
    CYSIGYR_CHECK(runtime->exceptionMode == ScriptExceptionBreakMode::Uncaught);
    host.setExceptionBreakMode(ScriptExceptionBreakMode::All);
    CYSIGYR_CHECK(runtime->exceptionMode == ScriptExceptionBreakMode::All);

    // DAP setBreakpoints, routed by extension.
    ScriptBreakpoint bps[2];
    bps[0].id = 1;
    bps[0].virtualPath = "game/ai.amock";
    bps[0].line = 3;
    bps[0].column = 5;
    bps[1].id = 2;
    bps[1].virtualPath = "game/ai.amock";
    bps[1].line = 0;
    auto statuses = host.setSourceBreakpoints("game/ai.amock", bps);
    CYSIGYR_REQUIRE(statuses.ok() && statuses.value().size() == 2);
    CYSIGYR_CHECK(statuses.value()[0].verified && statuses.value()[0].id == 1 && statuses.value()[0].column == 5);
    CYSIGYR_CHECK(!statuses.value()[1].verified && !statuses.value()[1].message.empty());
    CYSIGYR_CHECK(host.setSourceBreakpoints("game/ai.unknown", bps).code() == cysokl::ErrorCode::NotFound);
    CYSIGYR_CHECK(host.setSourceBreakpoints("game/ai.lmock", bps).code() == cysokl::ErrorCode::NotSupported);

    auto module = host.loadScriptAuto(loadRequest("game/ai.amock", "ok"));
    CYSIGYR_REQUIRE(module.ok());

    // The script thread hits line 3 and parks.
    cysokl::Result<Variant> scriptResult = cysokl::Status(cysokl::ErrorCode::Internal, "not run");
    std::thread script([&] {
        Variant args[] = {Variant(u32{1})};
        scriptResult = host.invokeExport(module.value(), "run", args);
    });
    CYSIGYR_REQUIRE(hook.waitForStops(1));
    CYSIGYR_CHECK(hook.reasons[0] == ScriptStopReason::Breakpoint);
    CYSIGYR_CHECK(hook.breakpointIds[0] == 1);
    CYSIGYR_CHECK(hook.stoppedThreads[0] == 1);
    CYSIGYR_CHECK(runtime->gate.isStopped(1));
    CYSIGYR_CHECK(runtime->gate.stoppedCount() == 1);

    // Inspection from this (debugger) thread runs on the parked script thread.
    auto threads = runtime->debugThreads();
    CYSIGYR_CHECK(threads.ok() && threads.value().size() == 1 && threads.value()[0].stopped);
    auto frames = runtime->stackTrace(1, 0, 0);
    CYSIGYR_REQUIRE(frames.ok() && frames.value().size() == 1);
    CYSIGYR_CHECK(frames.value()[0].line == 3 && frames.value()[0].column == 5);
    CYSIGYR_CHECK(frames.value()[0].threadId == 1);
    CYSIGYR_CHECK(runtime->inspectedOnScriptThread);
    auto scopes = runtime->scopes(frames.value()[0].frameId);
    CYSIGYR_REQUIRE(scopes.ok() && scopes.value().size() == 1);
    auto vars = runtime->variables(scopes.value()[0].variablesReference, 0, 0);
    CYSIGYR_CHECK(vars.ok() && vars.value().size() == 1 && vars.value()[0].name == "hp");
    auto eval = runtime->evaluate(frames.value()[0].frameId, "hp * 2");
    CYSIGYR_CHECK(eval.ok() && eval.value().value == "42" && eval.value().name == "hp * 2");

    CYSIGYR_CHECK(runtime->debugResume(1, ScriptDebugAction::Continue).ok());
    script.join();
    CYSIGYR_CHECK(scriptResult.ok() && scriptResult.value().tryGet<i32>() == 42);
    CYSIGYR_CHECK(hook.continued == 1);
    CYSIGYR_CHECK(!runtime->gate.isStopped(1));
    CYSIGYR_CHECK(runtime->stackTrace(1, 0, 0).code() == cysokl::ErrorCode::NotFound);
    CYSIGYR_CHECK(runtime->debugResume(1, ScriptDebugAction::Continue).code() == cysokl::ErrorCode::NotFound);

    // A 0.1-style runtime answers NotSupported to every asynchronous request.
    IScriptRuntime* legacy = host.findRuntime("mock-legacy");
    CYSIGYR_REQUIRE(legacy != nullptr);
    CYSIGYR_CHECK(legacy->debugPause(1).code() == cysokl::ErrorCode::NotSupported);
    CYSIGYR_CHECK(legacy->stackTrace(1, 0, 0).code() == cysokl::ErrorCode::NotSupported);
    CYSIGYR_CHECK(legacy->evaluate(0, "x").code() == cysokl::ErrorCode::NotSupported);
    host.shutdown();
}

CYSIGYR_TEST(AsyncDebuggingPausesAndAbortsOnClose) {
    TypeRegistry reg;
    ScriptHost host;
    CYSIGYR_REQUIRE(host.initialize(reg).ok());
    AsyncHook hook;
    host.setDebugHook(&hook);
    auto runtimePtr = std::make_unique<AsyncRuntime>();
    AsyncRuntime* runtime = runtimePtr.get();
    CYSIGYR_REQUIRE(host.registerRuntime(std::move(runtimePtr)).ok());
    auto module = host.loadScriptAuto(loadRequest("game/loop.amock", "ok"));
    CYSIGYR_REQUIRE(module.ok());

    // Pause requested before the thread reaches a safe point.
    CYSIGYR_CHECK(runtime->debugPause(2).ok());
    cysokl::Result<Variant> scriptResult = cysokl::Status(cysokl::ErrorCode::Internal, "not run");
    std::thread script([&] {
        Variant args[] = {Variant(u32{2})};
        scriptResult = host.invokeExport(module.value(), "run", args);
    });
    CYSIGYR_REQUIRE(hook.waitForStops(1));
    CYSIGYR_CHECK(hook.reasons[0] == ScriptStopReason::Pause);
    CYSIGYR_CHECK(runtime->gate.isStopped(2));

    // Debugger detached / runtime shutting down: the parked thread is released with Abort.
    runtime->gate.close();
    script.join();
    CYSIGYR_CHECK(scriptResult.code() == cysokl::ErrorCode::Cancelled);
    CYSIGYR_CHECK(runtime->gate.isClosed());
    CYSIGYR_CHECK(runtime->gate.stoppedCount() == 0);
    runtime->gate.reopen();
    CYSIGYR_CHECK(!runtime->gate.isClosed());

    // The pause request was consumed: the next run goes straight through.
    Variant args[] = {Variant(u32{2})};
    auto again = host.invokeExport(module.value(), "run", args);
    CYSIGYR_CHECK(again.ok() && again.value().tryGet<i32>() == 42);
    host.shutdown();
}

CYSIGYR_TEST(DebugGateEdgeCases) {
    ScriptDebugGate gate;
    CYSIGYR_CHECK(!gate.consumePauseRequest(1));
    CYSIGYR_CHECK(gate.resume(1, ScriptDebugAction::Continue).code() == cysokl::ErrorCode::NotFound);
    CYSIGYR_CHECK(gate.runOnStoppedThread(1, [] {}).code() == cysokl::ErrorCode::NotFound);

    // A resume issued from inside onParked is not lost, and tasks run inline on the parked thread itself.
    bool ranInline = false;
    const ScriptDebugAction action = gate.park(5, [&] {
        CYSIGYR_CHECK(gate.isStopped(5));
        CYSIGYR_CHECK(gate.runOnStoppedThread(5, [&] { ranInline = true; }).ok());
        CYSIGYR_CHECK(gate.resume(5, ScriptDebugAction::StepOver).ok());
    });
    CYSIGYR_CHECK(action == ScriptDebugAction::StepOver);
    CYSIGYR_CHECK(ranInline);
    CYSIGYR_CHECK(!gate.isStopped(5));

    // Pause for every thread: the first safe point takes it, once.
    gate.requestPause(kAllScriptThreads);
    CYSIGYR_CHECK(gate.consumePauseRequest(9));
    CYSIGYR_CHECK(!gate.consumePauseRequest(9));

    // Resume every parked thread at once.
    std::vector<std::thread> threads;
    std::vector<ScriptDebugAction> actions(3, ScriptDebugAction::Abort);
    for (u32 i = 0; i < 3; ++i) {
        threads.emplace_back([&gate, &actions, i] { actions[i] = gate.park(10 + i); });
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (gate.stoppedCount() < 3 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    CYSIGYR_CHECK(gate.stoppedCount() == 3);
    CYSIGYR_CHECK(gate.stoppedThreads().size() == 3);
    CYSIGYR_CHECK(gate.resume(kAllScriptThreads, ScriptDebugAction::Continue).ok());
    for (std::thread& t : threads) {
        t.join();
    }
    for (const ScriptDebugAction a : actions) {
        CYSIGYR_CHECK(a == ScriptDebugAction::Continue);
    }

    // Closed: park returns Abort at once.
    gate.close();
    CYSIGYR_CHECK(gate.park(1) == ScriptDebugAction::Abort);
}

int main() { return cysigyr::test::runAll("CySigyr.ScriptExtensionsRegression"); }
