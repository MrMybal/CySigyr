// CySigyr Example - CyInsightCapture.cpp
// An application-owned CyInsightLib session recording what CySigyr does (CYSIGYR_TRACE=ON): registrations,
// schema export, script loads, exports, ticks, hot reload, module unload and a debugger stop. A script runtime
// adds its own sites, one per script function, under CySigyr's. Built with tracing, the program reads its capture
// back and checks it. Run with an optional UTF-8 output path; the default is cysigyr.cytrace.
// Without tracing it does the same work and needs no CyInsightLib header or runtime.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/CySigyr.h"

#include <atomic>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#if CYSIGYR_TRACE_ENABLED
#include <CyInsightLib/CyInsight.hpp>
#include <CyInsightLib/Trace.hpp>

#include <unordered_map>
#include <unordered_set>
#endif

using namespace cysigyr;

namespace {

struct Turret {
    f32 heat = 0.0f;
    i32 shots = 0;
    i32 fire(i32 count) noexcept {
        shots += count;
        heat += 0.25f * static_cast<f32>(count);
        return shots;
    }
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(Turret, "demo.Turret");

namespace {

/// A stand-in for a Luau / C# / WASM plugin. A real runtime creates one site per script function when it compiles
/// a module (MakeSite locks: never per call) and opens a scope on it for each call.
class TracedRuntime final : public IScriptRuntime {
public:
    std::string_view runtimeName() const noexcept override { return "demo"; }
    std::string_view fileExtension() const noexcept override { return ".demo"; }
    ScriptRuntimeCapabilities capabilities() const noexcept override { return ScriptRuntimeCapabilities::HotReload; }

    cysokl::Status initialize(TypeRegistry& registry) override {
        registry_ = &registry;
        return cysokl::Status::success();
    }
    void shutdown() noexcept override { registry_ = nullptr; }

    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest& request) override {
        compile(request);
        ++stats_.loadedModules;
        return ScriptModuleHandle(1);
    }
    cysokl::Status hotReloadScript(ScriptModuleHandle, const ScriptLoadRequest& request) override {
        compile(request); // same function names and lines: the same sites come back
        return cysokl::Status::success();
    }
    cysokl::Status unloadScript(ScriptModuleHandle) override {
        if (stats_.loadedModules > 0) {
            --stats_.loadedModules;
        }
        return cysokl::Status::success();
    }
    void tick(f32) override { ++ticks_; }

    cysokl::Result<Variant> invokeExport(ScriptModuleHandle, std::string_view exportName,
                                         cysokl::Span<const Variant> args) override {
        ++stats_.totalInvocations;
        if (exportName != "fire" || args.empty() || registry_ == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Export not found");
        }
#if CYSIGYR_TRACE_ENABLED
        const cyi::ScopeToken token = cyi::ScopeBegin(fireSite_); // "Demo/fire", inside CySigyr's export scope
#endif
        auto target = args[0].tryGet<TypedPtrValue>();
        Variant count[] = {Variant(static_cast<i32>(3))};
        auto result = target ? registry_->invoke(AnyMutView::fromRaw(target->ptr, target->typeId), "fire", count)
                             : cysokl::Result<Variant>(cysokl::Status(cysokl::ErrorCode::InvalidArgument, "no target"));
#if CYSIGYR_TRACE_ENABLED
        cyi::ScopeEnd(token);
#endif
        return result;
    }

    void setLimits(const ScriptLimits&) noexcept override {}
    void setDebugHook(IScriptDebugHook*) noexcept override {}
    void onModuleUnregistered(ModuleId) noexcept override {}
    ScriptRuntimeStats stats() const noexcept override { return stats_; }

    [[nodiscard]] u32 ticks() const noexcept { return ticks_; }

private:
    void compile(const ScriptLoadRequest& request) {
#if CYSIGYR_TRACE_ENABLED
        // The script's own file and line: a profiler shows where the function is written.
        fireSite_ = cyi::MakeSite("Demo/fire", request.virtualPath, 1, "DemoScript");
#else
        CY_UNUSED(request);
#endif
    }

    TypeRegistry* registry_ = nullptr;
    ScriptRuntimeStats stats_{};
    u32 ticks_ = 0;
#if CYSIGYR_TRACE_ENABLED
    const cyi::Site* fireSite_ = nullptr;
#endif
};

/// One frame of an application: everything CySigyr records happens here.
bool runWorkload(TypeRegistry& registry, u32 frames) {
    const ModuleId gameplay = ModuleId::fromName("Gameplay");
    std::string schema;
    i32 shots = 0;
    u32 ticks = 0;
    {
        ModuleRegistrationScope module(registry, gameplay);
        module.reflect<Turret>("demo.Turret", [](auto& type) {
            type.template field<&Turret::heat>("heat", 1);
            type.template field<&Turret::shots>("shots", 2);
            type.template method<&Turret::fire>("fire", {"count"}).flags(MethodFlags::ScriptCallable);
        }).ignore();
        schema = SchemaExporter::exportJson(registry);

        ScriptHost host;
        if (host.initialize(registry).failed()) {
            return false;
        }
        auto runtime = std::make_unique<TracedRuntime>();
        const TracedRuntime* runtimeView = runtime.get();
        if (host.registerRuntime(std::move(runtime)).failed()) {
            return false;
        }

        const std::string source = "fire";
        ScriptLoadRequest request;
        request.virtualPath = "scripts/turret.demo";
        request.payload = cysokl::toBytes(source);
        auto handle = host.loadScriptAuto(request);
        if (handle.failed()) {
            return false;
        }

        Turret turret{};
        for (u32 frame = 0; frame < frames; ++frame) {
#if CYSIGYR_TRACE_ENABLED
            CYI_FRAME_BEGIN(frame);
#endif
            Variant args[] = {Variant::fromPtr(&turret)};
            shots = host.invokeExport(handle.value(), "fire", args).valueOr(Variant()).tryGet<i32>().value_or(0);
            host.tick(1.0f / 60.0f);
            if (frame == 1) {
                host.hotReloadScript(handle.value(), request).ignore();
            }
#if CYSIGYR_TRACE_ENABLED
            CYI_FRAME_END();
#endif
        }

        // A debugger stop: the script thread parks until the "debugger" (this thread) resumes it.
        ScriptDebugGate gate;
        std::atomic<bool> parked{false};
        std::thread scriptThread([&] {
#if CYSIGYR_TRACE_ENABLED
            CYI_THREAD_NAME("Script");
#endif
            (void)gate.park(7, [&] { parked.store(true); });
        });
        while (!parked.load()) {
            std::this_thread::yield();
        }
        while (gate.resume(7, ScriptDebugAction::Continue).failed()) {
            std::this_thread::yield();
        }
        scriptThread.join();

        host.unloadScript(handle.value()).ignore();
        ticks = runtimeView->ticks();
        // The module unloads with `module`: after the host, which stops listening on shutdown.
        host.shutdown();
    }
    std::printf("Turret fired %d shots over %u ticks; schema %zu bytes\n", shots, ticks, schema.size());
    return shots == static_cast<i32>(3 * frames) && ticks == frames && registry.findType("demo.Turret") == nullptr &&
           !schema.empty();
}

#if CYSIGYR_TRACE_ENABLED
class CaptureCheck final : public cyi::TraceVisitor {
public:
    void Site(const cyi::SiteInfo& site) override { names_[site.id] = site.name; }
    void Event(const cyi::TraceEvent& event) override {
        const auto name = names_.find(event.site);
        if (name == names_.end()) {
            return;
        }
        if (event.kind == cyi::Kind::Scope) {
            scopes.insert(name->second);
        } else if (event.kind == cyi::Kind::Value) {
            values.insert(name->second);
        }
    }
    std::unordered_set<std::string> scopes;
    std::unordered_set<std::string> values;

private:
    std::unordered_map<std::uint64_t, std::string> names_;
};

bool checkCapture(const std::string& file) {
    CaptureCheck check;
    cyi::TraceSummary summary;
    std::string error;
    if (!cyi::ReadTrace(file, check, summary, error, false) || !summary.complete) {
        std::fprintf(stderr, "Cannot read %s: %s\n", file.c_str(), error.c_str());
        return false;
    }
    bool ok = summary.dropped == 0;
    for (const char* expected :
         {"CySigyr/Registry/RegisterType", "CySigyr/Registry/UnregisterModule", "CySigyr/Schema/ExportJson",
          "CySigyr/Script/Initialize", "CySigyr/Script/RegisterRuntime", "CySigyr/Script/LoadScript",
          "CySigyr/Script/HotReloadScript", "CySigyr/Script/demo/InvokeExport", "CySigyr/Script/Tick",
          "CySigyr/Script/demo/Tick", "CySigyr/Script/UnloadScript", "CySigyr/Script/Shutdown",
          "CySigyr/Debug/Parked", "Demo/fire"}) {
        if (check.scopes.count(expected) == 0) {
            std::fprintf(stderr, "Missing scope %s\n", expected);
            ok = false;
        }
    }
    for (const char* expected : {"CySigyr/Registry/Types", "CySigyr/Script/Runtimes"}) {
        if (check.values.count(expected) == 0) {
            std::fprintf(stderr, "Missing value %s\n", expected);
            ok = false;
        }
    }
    std::printf("Capture %s: %zu scope sites, %llu events\n", ok ? "checked" : "INCOMPLETE", check.scopes.size(),
                static_cast<unsigned long long>(summary.events));
    return ok;
}
#endif

} // namespace

int main(int argc, char** argv) {
    TypeRegistry registry;
#if CYSIGYR_TRACE_ENABLED
    // CySigyr never creates a session: the application does, before the work it wants to see.
    cyi::Session session;
    cyi::Config config;
    config.file = argc > 1 ? argv[1] : "cysigyr.cytrace";
    config.background_thread = false;
    config.events_per_thread = 4096;
    std::string error;
    if (!session.Start(config, error)) {
        std::fprintf(stderr, "Tracing unavailable: %s\n", error.c_str());
        return 1;
    }
    CYI_THREAD_NAME("Application");
    const bool worked = runWorkload(registry, 4);
    session.Pump();
    session.Stop(); // threads joined and scopes closed
    return worked && checkCapture(config.file) ? 0 : 1;
#else
    CY_UNUSED(argc);
    CY_UNUSED(argv);
    std::puts("Trace OFF: no CyInsightLib header or runtime needed.");
    return runWorkload(registry, 4) ? 0 : 1;
#endif
}
