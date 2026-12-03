// CySigyr Example - MockScriptRuntimePlugin.cpp
// Minimal template showing how an external scripting plugin (Luau, C#, AngelScript, WASM, Nodal)
// implements IScriptRuntime and plugs into ScriptHost without embedding any language in CySigyr.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/CySigyr.h"

#include <cstdio>
#include <memory>

using namespace cysigyr;

struct CounterComponent {
    i32 count = 0;
    i32 increment(i32 delta) noexcept {
        count += delta;
        return count;
    }
};

CYSIGYR_DECLARE_TYPE_NAME(CounterComponent, "demo.Counter");

class MinimalPluginRuntime final : public IScriptRuntime {
public:
    std::string_view runtimeName() const noexcept override { return "demo-plugin"; }
    std::string_view fileExtension() const noexcept override { return ".demo"; }
    ScriptRuntimeCapabilities capabilities() const noexcept override { return ScriptRuntimeCapabilities::HotReload; }

    cysokl::Status initialize(TypeRegistry& registry) override {
        registry_ = &registry;
        return cysokl::Status::success();
    }
    void shutdown() noexcept override { registry_ = nullptr; }

    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest&) override {
        ++stats_.loadedModules;
        return ScriptModuleHandle(1);
    }
    cysokl::Status hotReloadScript(ScriptModuleHandle, const ScriptLoadRequest&) override {
        return cysokl::Status::success();
    }
    cysokl::Status unloadScript(ScriptModuleHandle) override {
        if (stats_.loadedModules > 0) {
            --stats_.loadedModules;
        }
        return cysokl::Status::success();
    }
    void tick(f32) override {}

    cysokl::Result<Variant> invokeExport(ScriptModuleHandle, std::string_view exportName,
                                         cysokl::Span<const Variant> args) override {
        ++stats_.totalInvocations;
        if (exportName == "bump" && !args.empty() && registry_ != nullptr) {
            if (auto ptr = args[0].tryGet<TypedPtrValue>()) {
                Variant delta[] = {Variant(static_cast<i32>(5))};
                return registry_->invoke(AnyMutView::fromRaw(ptr->ptr, ptr->typeId), "increment", delta);
            }
        }
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Export not found");
    }

    void setLimits(const ScriptLimits&) noexcept override {}
    void setDebugHook(IScriptDebugHook*) noexcept override {}
    void onModuleUnregistered(ModuleId) noexcept override {}
    ScriptRuntimeStats stats() const noexcept override { return stats_; }

private:
    TypeRegistry* registry_ = nullptr;
    ScriptRuntimeStats stats_{};
};

int main() {
    TypeRegistry reg;
    ModuleRegistrationScope scope(reg, ModuleId::fromName("DemoHost"));
    scope.reflect<CounterComponent>("demo.Counter", [](auto& type) {
        type.template field<&CounterComponent::count>("count", 1);
        type.template method<&CounterComponent::increment>("increment", {"delta"})
            .flags(MethodFlags::ScriptCallable);
    }).ignore();

    ScriptHost host;
    host.initialize(reg).ignore();
    host.registerRuntime(std::make_unique<MinimalPluginRuntime>()).ignore();

    const std::string src = "bump";
    auto h = host.loadScriptAuto(ScriptLoadRequest{"scripts/counter.demo", cysokl::toBytes(src)}).value();

    CounterComponent counter{};
    Variant args[] = {Variant::fromPtr(&counter)};
    const i32 next = host.invokeExport(h, "bump", args).value().tryGet<i32>().value_or(0);
    std::printf("MockScriptRuntimePlugin: counter = %d\n", next);
    host.shutdown();
    return next == 5 ? 0 : 1;
}
