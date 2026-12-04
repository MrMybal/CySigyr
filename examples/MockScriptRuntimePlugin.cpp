// CySigyr Example - MockScriptRuntimePlugin.cpp
// Minimal template showing how an external scripting plugin (Luau, C#, AngelScript, WASM, Nodal)
// implements IScriptRuntime and plugs into ScriptHost without embedding any language in CySigyr.
// 0.2: execution contexts (per-context limits) and callables handed to C++, invalidated when the script unloads.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/CySigyr.h"

#include <cstdio>
#include <memory>
#include <unordered_map>
#include <vector>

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
    ScriptRuntimeCapabilities capabilities() const noexcept override {
        return ScriptRuntimeCapabilities::HotReload | ScriptRuntimeCapabilities::ExecutionContexts;
    }

    cysokl::Status initialize(TypeRegistry& registry) override {
        registry_ = &registry;
        return cysokl::Status::success();
    }
    void shutdown() noexcept override { registry_ = nullptr; }

    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest& request) override {
        ++stats_.loadedModules;
        moduleContext_ = request.context; // a real runtime keeps one VM / sandbox per context
        return ScriptModuleHandle(1);
    }
    cysokl::Status hotReloadScript(ScriptModuleHandle, const ScriptLoadRequest&) override {
        return cysokl::Status::success();
    }
    cysokl::Status unloadScript(ScriptModuleHandle) override {
        // Closures of the script die with it: C++ holders get InvalidState instead of a dangling VM reference.
        for (const ScriptCallable& c : callables_) {
            c.invalidate();
        }
        callables_.clear();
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
        if (exportName == "budget") {
            // Hands C++ a closure; it runs under the limits of this module's context, whoever calls it.
            const u64 budget = limitsFor(moduleContext_).maxInstructions;
            auto made = makeScriptCallable([budget](cysokl::Span<const Variant>) -> cysokl::Result<Variant> {
                return Variant(budget);
            });
            if (made.failed()) {
                return made.status();
            }
            callables_.push_back(made.value());
            return Variant(std::move(made).value());
        }
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Export not found");
    }

    void setLimits(const ScriptLimits& limits) noexcept override { defaultLimits_ = limits; }
    void setContextLimits(ScriptContextId context, const ScriptLimits& limits) override {
        if (context == kDefaultScriptContext) {
            setLimits(limits);
        } else {
            contextLimits_[context] = limits;
        }
    }
    void clearContextLimits(ScriptContextId context) noexcept override { contextLimits_.erase(context); }
    void setDebugHook(IScriptDebugHook*) noexcept override {}
    void onModuleUnregistered(ModuleId) noexcept override {}
    ScriptRuntimeStats stats() const noexcept override { return stats_; }

private:
    [[nodiscard]] ScriptLimits limitsFor(ScriptContextId context) const {
        const auto it = contextLimits_.find(context);
        return it != contextLimits_.end() ? it->second : defaultLimits_;
    }

    TypeRegistry* registry_ = nullptr;
    ScriptRuntimeStats stats_{};
    ScriptLimits defaultLimits_{};
    std::unordered_map<ScriptContextId, ScriptLimits> contextLimits_;
    ScriptContextId moduleContext_ = kDefaultScriptContext;
    std::vector<ScriptCallable> callables_;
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
    constexpr ScriptContextId kModContext = 1;
    ScriptLimits modLimits = ScriptLimits::sandboxed();
    modLimits.maxInstructions = 1000;
    host.setContextLimits(kModContext, modLimits);

    ScriptLoadRequest request;
    request.virtualPath = "scripts/counter.demo";
    request.payload = cysokl::toBytes(src);
    request.context = kModContext;
    auto h = host.loadScriptAuto(request).value();

    CounterComponent counter{};
    Variant args[] = {Variant::fromPtr(&counter)};
    const i32 next = host.invokeExport(h, "bump", args).value().tryGet<i32>().value_or(0);
    std::printf("MockScriptRuntimePlugin: counter = %d\n", next);

    // A callable from the script, typed on the C++ side.
    const ScriptFunction<u64()> budget(*host.invokeExport(h, "budget").value().tryGet<ScriptCallable>());
    const u64 modBudget = budget().valueOr(0);
    std::printf("MockScriptRuntimePlugin: context budget = %llu\n", static_cast<unsigned long long>(modBudget));
    host.unloadScript(h).ignore();
    const bool invalidated = budget().code() == cysokl::ErrorCode::InvalidState;
    host.shutdown();
    return next == 5 && modBudget == 1000 && invalidated ? 0 : 1;
}
