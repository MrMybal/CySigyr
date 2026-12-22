// CySigyr - Audit20261222Regression.cpp
// Regression tests for the findings of the 2026-12-22 library audit. Each test names the finding it locks down
// (B4, B5, ...).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"
#include "cysigyr/Macros.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace cysigyr;

namespace {

struct A22Numbers {
    f32 f = 1.0f;
    f64 d = 1.0;
    u8 b = 1;
    u32 u = 1;
    u64 w = 1;
    f32 lastF = 0.0f;
    u32 lastU = 0;

    void setF(f32 v) { lastF = v; }
    void setU(u32 v) { lastU = v; }
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22Numbers, "a22.Numbers");

namespace {

void describeNumbers(TypeBuilder<A22Numbers>& type) {
    type.field<&A22Numbers::f>("f");
    type.field<&A22Numbers::d>("d");
    type.field<&A22Numbers::b>("b");
    type.field<&A22Numbers::u>("u");
    type.field<&A22Numbers::w>("w");
    type.method<&A22Numbers::setF>("setF", {"v"});
    type.method<&A22Numbers::setU>("setU", {"v"});
}

template <typename T, typename Describe>
[[nodiscard]] cysokl::Status reflectInto(TypeRegistry& registry, std::string_view name, const Describe& describe,
                                         ModuleId module = kDefaultModuleId) {
    TypeBuilder<T> builder(name, module);
    describe(builder);
    return registry.registerType(std::move(builder).build());
}

} // namespace

// ---------------------------------------------------------------------------------------------------
// B4: a finite number no f32 is near became an infinity, and the call succeeded
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(B4_FiniteNumberOutOfF32RangeIsRefused) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Numbers>(registry, "a22.Numbers", &describeNumbers).ok());
    A22Numbers object;
    const AnyMutView view = AnyMutView::from(object);

    for (const f64 tooLarge : {1e39, -1e39, std::numeric_limits<f64>::max(), 3.5e38}) {
        CYSIGYR_CHECK(registry.setField(view, "f", Variant(tooLarge)).code() == cysokl::ErrorCode::OutOfRange);
        CYSIGYR_CHECK(object.f == 1.0f); // untouched
        const Variant args[] = {Variant(tooLarge)};
        const auto called = registry.invoke(view, "setF", args);
        CYSIGYR_CHECK(called.failed() && called.status().code() == cysokl::ErrorCode::OutOfRange);
        CYSIGYR_CHECK(object.lastF == 0.0f);
    }
}

CYSIGYR_TEST(B4_ValuesThatFitOrAreAlreadyInfiniteStillPass) {
    constexpr f32 kMax = std::numeric_limits<f32>::max();
    // The shortest text of the largest f32, "3.4028235e38", reads as an f64 slightly above it: still that f32.
    CYSIGYR_CHECK(Variant(3.4028235e38).extract<f32>().value() == kMax);
    CYSIGYR_CHECK(Variant(-3.4028235e38).extract<f32>().value() == -kMax);
    CYSIGYR_CHECK(Variant(static_cast<f64>(kMax)).extract<f32>().value() == kMax);
    CYSIGYR_CHECK(Variant(0.1).extract<f32>().value() == 0.1f);
    CYSIGYR_CHECK(Variant(1e-60).extract<f32>().value() == 0.0f); // underflow rounds to zero: not an infinity
    CYSIGYR_CHECK(Variant(std::numeric_limits<u64>::max()).extract<f32>().value() == 18446744073709551616.0f);
    // An infinity or a NaN is what the caller gave, not an accident of the conversion.
    CYSIGYR_CHECK(std::isinf(Variant(std::numeric_limits<f64>::infinity()).extract<f32>().value()));
    CYSIGYR_CHECK(std::isnan(Variant(std::numeric_limits<f64>::quiet_NaN()).extract<f32>().value()));
    CYSIGYR_CHECK(Variant(1e39).extract<f64>().value() == 1e39);
}

// ---------------------------------------------------------------------------------------------------
// B5: a whole floating-point number was refused by every unsigned parameter and field
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(B5_WholeRealIsAnUnsignedValue) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Numbers>(registry, "a22.Numbers", &describeNumbers).ok());
    A22Numbers object;
    const AnyMutView view = AnyMutView::from(object);

    const Variant three[] = {Variant(3.0)};
    CYSIGYR_CHECK(registry.invoke(view, "setU", three).ok());
    CYSIGYR_CHECK(object.lastU == 3u);
    CYSIGYR_CHECK(registry.setField(view, "u", Variant(4294967295.0)).ok() && object.u == 4294967295u);
    CYSIGYR_CHECK(registry.setField(view, "b", Variant(255.0f)).ok() && object.b == 255u);
    CYSIGYR_CHECK(registry.setField(view, "w", Variant(9223372036854775808.0)).ok() &&
                  object.w == 9223372036854775808ull);
    CYSIGYR_CHECK(Variant(0.0).asU64() == std::optional<u64>(0));
    CYSIGYR_CHECK(Variant(-0.0).asU64() == std::optional<u64>(0));
}

CYSIGYR_TEST(B5_OtherRealsAreStillRefusedByUnsigned) {
    CYSIGYR_CHECK(Variant(256.0).extract<u8>().status().code() == cysokl::ErrorCode::OutOfRange);
    CYSIGYR_CHECK(Variant(4294967296.0).extract<u32>().status().code() == cysokl::ErrorCode::OutOfRange);
    for (const f64 refused : {2.5, -1.0, 18446744073709551616.0, 1e300, std::numeric_limits<f64>::infinity(),
                              std::numeric_limits<f64>::quiet_NaN()}) {
        CYSIGYR_CHECK(!Variant(refused).asU64().has_value());
        CYSIGYR_CHECK(Variant(refused).extract<u32>().failed());
    }
}

// ---------------------------------------------------------------------------------------------------
// B2: ScriptHost held its configuration lock while it called the runtimes
// ---------------------------------------------------------------------------------------------------

namespace {

/// Set when threads of a deadlocked case are still running: main then leaves without waiting for them.
bool gThreadsStuck = false;

/// Like a real VM: one lock, held while a script runs and taken by every configuration call.
class A22LockedRuntime final : public IScriptRuntime {
public:
    explicit A22LockedRuntime(std::string name = "a22-locked") : name_(std::move(name)) {}

    std::recursive_mutex vm;
    std::atomic<int> waitingForVm{0}; ///< Calls that asked for `vm` and do not have it yet.
    std::function<void()> script;     ///< What the next invokeExport runs, `vm` held.

    // What the host gave this runtime (guarded by vm).
    ScriptLimits limits{};
    std::vector<std::pair<ScriptContextId, ScriptLimits>> contexts;
    IScriptDebugHook* hook = nullptr;
    std::vector<std::string> breakpoints;
    ScriptExceptionBreakMode exceptionMode = ScriptExceptionBreakMode::Never;

    std::string_view runtimeName() const noexcept override { return name_; }
    std::string_view fileExtension() const noexcept override { return ".a22"; }
    ScriptRuntimeCapabilities capabilities() const noexcept override {
        return ScriptRuntimeCapabilities::ExecutionContexts | ScriptRuntimeCapabilities::AsyncDebugging;
    }
    cysokl::Status initialize(TypeRegistry&) override { return cysokl::Status::success(); }
    void shutdown() noexcept override { const Vm lock(*this); }
    cysokl::Result<ScriptModuleHandle> loadScript(const ScriptLoadRequest&) override { return ScriptModuleHandle(1); }
    cysokl::Status hotReloadScript(ScriptModuleHandle, const ScriptLoadRequest&) override {
        return cysokl::Status::success();
    }
    cysokl::Status unloadScript(ScriptModuleHandle) override { return cysokl::Status::success(); }
    void tick(f32) override {}
    cysokl::Result<Variant> invokeExport(ScriptModuleHandle, std::string_view, cysokl::Span<const Variant>) override {
        const Vm lock(*this);
        if (const std::function<void()> run = std::exchange(script, nullptr)) {
            run();
        }
        return Variant::makeVoid();
    }
    void setLimits(const ScriptLimits& l) noexcept override {
        const Vm lock(*this);
        limits = l;
    }
    void setContextLimits(ScriptContextId context, const ScriptLimits& l) override {
        const Vm lock(*this);
        clearLocked(context);
        contexts.emplace_back(context, l);
    }
    void clearContextLimits(ScriptContextId context) noexcept override {
        const Vm lock(*this);
        clearLocked(context);
    }
    void setDebugHook(IScriptDebugHook* h) noexcept override {
        const Vm lock(*this);
        hook = h;
    }
    void addBreakpoint(const ScriptBreakpoint& bp) override {
        const Vm lock(*this);
        breakpoints.push_back(bp.virtualPath);
    }
    void clearBreakpoints() noexcept override {
        const Vm lock(*this);
        breakpoints.clear();
    }
    cysokl::Status setExceptionBreakMode(ScriptExceptionBreakMode mode) override {
        const Vm lock(*this);
        exceptionMode = mode;
        return cysokl::Status::success();
    }
    void onModuleUnregistered(ModuleId) noexcept override {}
    ScriptRuntimeStats stats() const noexcept override { return {}; }

private:
    struct Vm {
        explicit Vm(A22LockedRuntime& r) : runtime(r) {
            runtime.waitingForVm.fetch_add(1);
            runtime.vm.lock();
            runtime.waitingForVm.fetch_sub(1);
        }
        ~Vm() { runtime.vm.unlock(); }
        CY_NON_COPYABLE_NON_MOVABLE(Vm);
        A22LockedRuntime& runtime;
    };

    void clearLocked(ScriptContextId context) noexcept {
        std::erase_if(contexts, [&](const auto& entry) { return entry.first == context; });
    }

    std::string name_;
};

struct A22Hook final : IScriptDebugHook {
    ScriptDebugAction onBreakpoint(std::string_view, const ScriptStackFrame&,
                                   cysokl::Span<const ScriptStackFrame>) noexcept override {
        return ScriptDebugAction::Continue;
    }
};

[[nodiscard]] ScriptLimits a22Limits(u64 instructions) {
    ScriptLimits limits{};
    limits.maxInstructions = instructions;
    return limits;
}

[[nodiscard]] ScriptBreakpoint a22Breakpoint(std::string path) {
    ScriptBreakpoint bp{};
    bp.virtualPath = std::move(path);
    return bp;
}

struct A22HostFixture {
    TypeRegistry registry;
    ScriptHost host;
    A22LockedRuntime* runtime = nullptr;
    HostScriptHandle script;

    A22HostFixture() {
        CYSIGYR_CHECK(host.initialize(registry).ok());
        auto owned = std::make_unique<A22LockedRuntime>();
        runtime = owned.get();
        CYSIGYR_CHECK(host.registerRuntime(std::move(owned)).ok());
        ScriptLoadRequest request;
        request.virtualPath = "x.a22";
        script = host.loadScriptAuto(request).value();
    }
};

using HostCall = std::function<void(ScriptHost&)>;

/// A script (thread A) calls `fromScript` on the host while thread B is inside `fromOutside`, waiting for the VM
/// the script holds. True when both calls returned.
[[nodiscard]] bool crossingCallsReturn(const HostCall& fromScript, const HostCall& fromOutside) {
    struct State {
        A22HostFixture fixture;
        std::mutex mutex;
        std::condition_variable cv;
        bool scriptRuns = false;
        int returned = 0;
    };
    auto state = std::make_shared<State>();
    const auto finished = [state] {
        const std::lock_guard lock(state->mutex);
        ++state->returned;
        state->cv.notify_all();
    };
    A22LockedRuntime* const runtime = state->fixture.runtime; // `fromOutside` may destroy it: not used at the end
    runtime->script = [state, runtime, fromScript] {
        {
            const std::lock_guard lock(state->mutex);
            state->scriptRuns = true;
            state->cv.notify_all();
        }
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (runtime->waitingForVm.load() == 0 && std::chrono::steady_clock::now() < limit) {
            std::this_thread::yield();
        }
        CYSIGYR_CHECK(runtime->waitingForVm.load() != 0);
        fromScript(state->fixture.host);
    };
    std::thread a([state, finished] {
        state->fixture.host.invokeExport(state->fixture.script, "run").status().ignore();
        finished();
    });
    std::thread b([state, finished, fromOutside] {
        {
            std::unique_lock lock(state->mutex);
            state->cv.wait(lock, [&] { return state->scriptRuns; });
        }
        fromOutside(state->fixture.host);
        finished();
    });
    bool bothReturned = false;
    {
        std::unique_lock lock(state->mutex);
        bothReturned = state->cv.wait_for(lock, std::chrono::seconds(5), [&] { return state->returned == 2; });
    }
    if (bothReturned) {
        a.join();
        b.join();
    } else {
        gThreadsStuck = true;
        a.detach();
        b.detach();
    }
    return bothReturned;
}

} // namespace

CYSIGYR_TEST(B2_ScriptAndHostConfigureTogether) {
    static A22Hook hook;
    const struct {
        const char* name;
        HostCall call;
    } settings[] = {
        {"setLimits", [](ScriptHost& h) { h.setLimits(a22Limits(7)); }},
        {"setContextLimits", [](ScriptHost& h) { h.setContextLimits(3, a22Limits(8)); }},
        {"clearContextLimits",
         [](ScriptHost& h) {
             h.setContextLimits(4, a22Limits(9));
             h.clearContextLimits(4);
             h.clearContextLimits(kDefaultScriptContext);
         }},
        {"setDebugHook", [](ScriptHost& h) { h.setDebugHook(&hook); }},
        {"addBreakpoint", [](ScriptHost& h) { h.addBreakpoint(a22Breakpoint("b.a22")); }},
        {"clearBreakpoints", [](ScriptHost& h) { h.clearBreakpoints(); }},
        {"setExceptionBreakMode", [](ScriptHost& h) { h.setExceptionBreakMode(ScriptExceptionBreakMode::All); }},
        {"unregisterRuntime", [](ScriptHost& h) { h.unregisterRuntime("a22-locked").ignore(); }},
    };
    for (const auto& outside : settings) {
        const bool returned = crossingCallsReturn([](ScriptHost& h) { h.setLimits(a22Limits(5)); }, outside.call);
        if (!returned) {
            std::fprintf(stderr, "  deadlock: setLimits from a script, %s from another thread\n", outside.name);
        }
        CYSIGYR_CHECK(returned);
        if (!returned) {
            return; // one is enough: each stuck case waits five seconds
        }
    }
    for (const auto& inside : settings) {
        if (std::string_view(inside.name) == "unregisterRuntime") {
            continue; // a runtime cannot be shut down from its own script
        }
        CYSIGYR_CHECK(crossingCallsReturn(inside.call, [](ScriptHost& h) { h.setLimits(a22Limits(6)); }));
    }
    // Reading a setting must not wait either.
    CYSIGYR_CHECK(crossingCallsReturn([](ScriptHost& h) { static_cast<void>(h.contextLimits(3)); },
                                      [](ScriptHost& h) { h.setLimits(a22Limits(6)); }));
}

CYSIGYR_TEST(B2_EveryRuntimeEndsWithTheHostsSettings) {
    static A22Hook hooks[4];
    for (int round = 0; round < 60; ++round) {
        A22HostFixture f;
        constexpr int kThreads = 4;
        std::atomic<bool> go{false};
        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&, t] {
                while (!go.load(std::memory_order_acquire)) {
                }
                for (int i = 0; i < 8; ++i) {
                    const auto n = static_cast<u64>(t * 100 + i + 1);
                    f.host.setLimits(a22Limits(n));
                    f.host.setContextLimits(5, a22Limits(n));
                    if (i % 3 == t % 3) {
                        f.host.clearContextLimits(5);
                    }
                    f.host.setDebugHook(&hooks[t]);
                    f.host.addBreakpoint(a22Breakpoint(std::to_string(n)));
                    if (i == 4) {
                        f.host.clearBreakpoints();
                    }
                    f.host.setExceptionBreakMode(i % 2 == 0 ? ScriptExceptionBreakMode::All
                                                            : ScriptExceptionBreakMode::Uncaught);
                }
            });
        }
        go.store(true, std::memory_order_release);
        // Registered while the settings change: it must miss none of them.
        auto late = std::make_unique<A22LockedRuntime>("a22-late");
        A22LockedRuntime* const second = late.get();
        CYSIGYR_CHECK(f.host.registerRuntime(std::move(late)).ok());
        for (std::thread& thread : threads) {
            thread.join();
        }
        // A runtime registered now is given exactly what the host keeps.
        auto fresh = std::make_unique<A22LockedRuntime>("a22-reference");
        const A22LockedRuntime* const reference = fresh.get();
        CYSIGYR_REQUIRE(f.host.registerRuntime(std::move(fresh)).ok());
        for (const A22LockedRuntime* runtime : {f.runtime, second}) {
            CYSIGYR_CHECK(runtime->limits.maxInstructions == reference->limits.maxInstructions);
            CYSIGYR_REQUIRE(runtime->contexts.size() == reference->contexts.size());
            CYSIGYR_CHECK(runtime->contexts.empty() || runtime->contexts.front().second.maxInstructions ==
                                                           reference->contexts.front().second.maxInstructions);
            CYSIGYR_CHECK(runtime->hook == reference->hook && reference->hook != nullptr);
            CYSIGYR_CHECK(runtime->breakpoints == reference->breakpoints); // same ones, once each, in order
            CYSIGYR_CHECK(runtime->exceptionMode == reference->exceptionMode);
        }
        CYSIGYR_CHECK(f.host.contextLimits(kDefaultScriptContext).maxInstructions ==
                      reference->limits.maxInstructions);
    }
}

// ---------------------------------------------------------------------------------------------------
// B3: hot reload, the new version loaded before the old one leaves: its types were gone afterwards
// ---------------------------------------------------------------------------------------------------

namespace {

/// Three C++ types declared under one canonical name: three versions of a module, or three modules.
struct A22PlugV1 {
    i32 one = 1;
};
struct A22PlugV2 {
    i32 one = 1;
    i32 two = 2;
};
struct A22PlugV3 {
    i32 three = 3;
};
enum class A22ModeV1 : u8 { Off, On };
enum class A22ModeV2 : u8 { Off, On, Auto };

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22PlugV1, "a22.Plug");
CYSIGYR_DECLARE_TYPE_NAME(A22PlugV2, "a22.Plug");
CYSIGYR_DECLARE_TYPE_NAME(A22PlugV3, "a22.Plug");
CYSIGYR_DECLARE_TYPE_NAME(A22ModeV1, "a22.Mode");
CYSIGYR_DECLARE_TYPE_NAME(A22ModeV2, "a22.Mode");

namespace {

void describePlugV1(TypeBuilder<A22PlugV1>& type) { type.field<&A22PlugV1::one>("one"); }
void describePlugV2(TypeBuilder<A22PlugV2>& type) {
    type.field<&A22PlugV2::one>("one");
    type.field<&A22PlugV2::two>("two");
}
void describePlugV3(TypeBuilder<A22PlugV3>& type) { type.field<&A22PlugV3::three>("three"); }
void describeModeV1(EnumBuilder<A22ModeV1>& type) { type.value("Off", A22ModeV1::Off).value("On", A22ModeV1::On); }
void describeModeV2(EnumBuilder<A22ModeV2>& type) {
    type.value("Off", A22ModeV2::Off).value("On", A22ModeV2::On).value("Auto", A22ModeV2::Auto);
}

constexpr const char* kPlug = "a22.Plug";

/// What a CYSIGYR_REFLECT of a module makes when the module is loaded, and destroys when it is unloaded.
template <typename T>
using A22Loaded = std::unique_ptr<detail::StaticTypeRegistrar<T>>;

template <typename T>
[[nodiscard]] A22Loaded<T> load(ModuleId module, void (*describe)(TypeBuilder<T>&)) {
    return std::make_unique<detail::StaticTypeRegistrar<T>>(module, kPlug, describe);
}

[[nodiscard]] bool plugHas(const TypeRegistry& registry, const char* field) {
    const TypeMeta* meta = registry.findType(kPlug);
    return meta != nullptr && meta->findField(field) != nullptr;
}

/// Records whether the name was free when the removal was announced.
struct A22RemovalListener final : IModuleLifecycleListener {
    const TypeRegistry* registry = nullptr;
    int calls = 0;
    bool nameWasFree = true;

    void onModuleUnregistered(ModuleId) noexcept override {
        ++calls;
        nameWasFree = nameWasFree && registry->findType(kPlug) == nullptr;
    }
};

} // namespace

CYSIGYR_TEST(B3_NewVersionTakesOverWhenTheOldOneIsUnloaded) {
    GlobalRegistryScope scope(GlobalRegistryScope::Declarations::Skip);
    TypeRegistry& registry = scope.registry();
    A22RemovalListener listener;
    listener.registry = &registry;
    registry.addModuleListener(&listener);

    const ModuleId module = ModuleId::fromName("a22.plug"); // the same module id for both versions
    auto v1 = load<A22PlugV1>(module, &describePlugV1);
    auto v2 = load<A22PlugV2>(module, &describePlugV2);
    CYSIGYR_CHECK(plugHas(registry, "one") && !plugHas(registry, "two")); // the first one there keeps the name
    CYSIGYR_CHECK(registry.staticRegistrationFailures().size() == 1);

    v1.reset();
    CYSIGYR_CHECK(plugHas(registry, "two"));
    CYSIGYR_CHECK(v2->registeredIn == &registry && v2->refusedBy == nullptr);
    CYSIGYR_CHECK(registry.staticRegistrationFailures().empty()); // the refusal is over
    CYSIGYR_CHECK(listener.calls == 1 && listener.nameWasFree);   // caches are purged before the name is taken

    v2.reset();
    CYSIGYR_CHECK(registry.findType(kPlug) == nullptr);
    registry.removeModuleListener(&listener);
}

CYSIGYR_TEST(B3_NewVersionTakesOverWhenTheHostUnregistersTheModule) {
    GlobalRegistryScope scope(GlobalRegistryScope::Declarations::Skip);
    TypeRegistry& registry = scope.registry();
    const ModuleId module = ModuleId::fromName("a22.plug");
    auto v1 = load<A22PlugV1>(module, &describePlugV1);
    auto mode1 = std::make_unique<detail::StaticEnumRegistrar<A22ModeV1>>(module, "a22.Mode", &describeModeV1);
    auto v2 = load<A22PlugV2>(module, &describePlugV2);
    auto mode2 = std::make_unique<detail::StaticEnumRegistrar<A22ModeV2>>(module, "a22.Mode", &describeModeV2);
    CYSIGYR_CHECK(registry.staticRegistrationFailures().size() == 2);

    CYSIGYR_CHECK(registry.unregisterModule(module) == 2);
    CYSIGYR_CHECK(plugHas(registry, "two"));
    CYSIGYR_REQUIRE(registry.findEnum("a22.Mode") != nullptr);
    CYSIGYR_CHECK(registry.findEnum("a22.Mode")->entries.size() == 3);
    CYSIGYR_CHECK(registry.staticRegistrationFailures().empty());

    // Then the old version is unloaded for good: it owns nothing any more.
    v1.reset();
    mode1.reset();
    CYSIGYR_CHECK(plugHas(registry, "two") && registry.findEnum("a22.Mode") != nullptr);
    CYSIGYR_CHECK(registry.staticRegistrationFailures().empty());
}

CYSIGYR_TEST(B3_SharedContainerTypeSurvivesTheModuleThatHeldIt) {
    using Floats = cysokl::Vector<f32>;
    constexpr u64 kModuleA = 0xA22A;
    constexpr u64 kModuleB = 0xA22B;
    GlobalRegistryScope scope(GlobalRegistryScope::Declarations::Skip);
    TypeRegistry& registry = scope.registry();
    auto fromA = std::make_unique<detail::StaticContainerRegistrar<Floats, kModuleA>>();
    auto fromB = std::make_unique<detail::StaticContainerRegistrar<Floats, kModuleB>>();
    CYSIGYR_REQUIRE(registry.findType<Floats>() != nullptr);
    CYSIGYR_CHECK(registry.findType<Floats>()->moduleId == ModuleId::fromValue(kModuleA));

    fromA.reset();
    CYSIGYR_REQUIRE(registry.findType<Floats>() != nullptr);
    CYSIGYR_CHECK(registry.findType<Floats>()->moduleId == ModuleId::fromValue(kModuleB));
    CYSIGYR_CHECK(registry.findType<Floats>()->sequence != nullptr);
    CYSIGYR_CHECK(registry.staticRegistrationFailures().empty());
    fromB.reset();
    CYSIGYR_CHECK(registry.findType<Floats>() == nullptr);
}

CYSIGYR_TEST(B3_RefusalsFollowTheDeclarationsThatRemain) {
    GlobalRegistryScope scope(GlobalRegistryScope::Declarations::Skip);
    TypeRegistry& registry = scope.registry();
    auto first = load<A22PlugV1>(ModuleId::fromValue(30), &describePlugV1);
    auto higher = load<A22PlugV2>(ModuleId::fromValue(20), &describePlugV2);
    auto lower = load<A22PlugV3>(ModuleId::fromValue(10), &describePlugV3);
    CYSIGYR_CHECK(registry.staticRegistrationFailures().size() == 2);

    // Two candidates: the lower module id takes the name, as in registerStaticDeclarations.
    CYSIGYR_CHECK(registry.unregisterType(TypeId::fromName(kPlug)));
    CYSIGYR_CHECK(plugHas(registry, "three"));
    CYSIGYR_CHECK(higher->refusedBy == &registry && lower->registeredIn == &registry);
    const auto refused = registry.staticRegistrationFailures();
    CYSIGYR_CHECK(refused.size() == 1 && refused.front().rfind("a22.Plug: ", 0) == 0);
    CYSIGYR_CHECK(first->registeredIn == nullptr && first->refusedBy == nullptr);

    // A refused declaration that goes away takes its refusal with it.
    higher.reset();
    CYSIGYR_CHECK(registry.staticRegistrationFailures().empty());
    CYSIGYR_CHECK(plugHas(registry, "three"));
}

// ---------------------------------------------------------------------------------------------------
// O1: readers take one part of the registry's lock each; writers take them all
// ---------------------------------------------------------------------------------------------------

namespace {

struct A22Root {
    i32 root = 11;
};
struct A22Branch : A22Root {
    i32 branch = 22;
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22Root, "a22.Root");
CYSIGYR_DECLARE_TYPE_NAME(A22Branch, "a22.Branch");

namespace {

void describeRoot(TypeBuilder<A22Root>& type) { type.field<&A22Root::root>("root"); }
void describeBranch(TypeBuilder<A22Branch>& type) {
    type.base<A22Root>();
    type.field<&A22Branch::branch>("branch");
}

[[nodiscard]] bool fieldIs(const TypeRegistry& registry, AnyView view, std::string_view name, i32 expected) {
    const auto value = registry.getField(view, name);
    return value.ok() && value.value().tryGet<i32>() == expected;
}

} // namespace

CYSIGYR_TEST(O1_ReadersSeeEveryRegistrationWhateverTheirThread) {
    // More threads than the lock has parts, so that some of them share one. A module comes and goes meanwhile.
    constexpr int kReaders = 20;
    constexpr int kReloads = 60;
    const ModuleId plugin = ModuleId::fromName("a22.reload");
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Root>(registry, "a22.Root", &describeRoot).ok());

    std::atomic<bool> stop{false};
    std::atomic<int> wrong{0};
    std::atomic<int> epoch{0}; // odd: the module is registered, and stays so until every reader has seen it
    std::atomic<int> seen{0};
    std::vector<std::thread> readers;
    for (int i = 0; i < kReaders; ++i) {
        readers.emplace_back([&]() {
            const A22Branch object;
            const AnyView view = AnyView::from(object);
            const AnyView rootView = AnyView::from(static_cast<const A22Root&>(object));
            int lastSeen = 0;
            FieldLookupResult held; // outlives the module it comes from
            while (!stop.load(std::memory_order_acquire)) {
                wrong += fieldIs(registry, rootView, "root", 11) ? 0 : 1;
                const auto branch = registry.getField(view, "branch"); // there or not, never something else
                wrong += (branch.ok() ? branch.value().tryGet<i32>() == 22
                                      : branch.status().code() == cysokl::ErrorCode::NotFound)
                             ? 0
                             : 1;
                const int now = epoch.load(std::memory_order_acquire);
                if (now != lastSeen) { // a stable phase: what this thread cached before must not show
                    const bool registered = now % 2 != 0;
                    wrong += fieldIs(registry, view, "branch", 22) == registered ? 0 : 1;
                    wrong += fieldIs(registry, view, "root", 11) == registered ? 0 : 1;
                    if (registered) {
                        held = registry.findFieldRecursive(view.typeId(), "branch");
                        wrong += held ? 0 : 1;
                    } else if (held) {
                        wrong += held.field->name == "branch" && held.declaringType->canonicalName == "a22.Branch" ? 0 : 1;
                        held = FieldLookupResult{};
                    }
                    lastSeen = now;
                    seen.fetch_add(1, std::memory_order_acq_rel);
                }
            }
        });
    }
    const auto announce = [&](int value) {
        seen.store(0, std::memory_order_release);
        epoch.store(value, std::memory_order_release);
        while (seen.load(std::memory_order_acquire) != kReaders) {
            std::this_thread::yield();
        }
    };
    int notReleased = 0;
    for (int reload = 0; reload < kReloads; ++reload) {
        wrong += reflectInto<A22Branch>(registry, "a22.Branch", &describeBranch, plugin).ok() ? 0 : 1;
        const std::weak_ptr<const TypeMeta> meta = registry.findTypeShared(TypeId::of<A22Branch>());
        announce(2 * reload + 1);
        wrong += registry.unregisterModule(plugin) == 1 ? 0 : 1;
        announce(2 * reload + 2);
        // Nobody holds a result any more: no thread may keep the description of a module that is gone, whose
        // functions may be unloaded next.
        notReleased += meta.expired() ? 0 : 1;
    }
    stop.store(true, std::memory_order_release);
    for (std::thread& reader : readers) {
        reader.join();
    }
    CYSIGYR_CHECK(wrong.load() == 0);
    CYSIGYR_CHECK(notReleased == 0);
}

// ---------------------------------------------------------------------------------------------------
// A1: ScriptFunction<std::string_view(...)> does not compile (tests/compile_fail); what to return instead
// ---------------------------------------------------------------------------------------------------

CYSIGYR_TEST(A1_TextReturnedByAScriptFunctionIsOwned) {
    const std::string longText(100, 'x');
    const ScriptFunction<std::string(i32)> text = [&](i32) { return longText; };
    CYSIGYR_CHECK(text(1).value() == longText);
    const ScriptFunction<cysokl::String(i32)> sokl = [&](i32) { return cysokl::String(longText); };
    CYSIGYR_CHECK(sokl(1).value().view() == longText);
}

// ---------------------------------------------------------------------------------------------------
// A2: a description with two members of one name or one id was accepted, the first one winning in silence
// ---------------------------------------------------------------------------------------------------

namespace {

struct A22Members {
    i32 a = 1;
    i32 b = 2;
    Signal<i32> onA;
    Signal<i32> onB;

    void run() {}
    void run(i32) {}
    void stop() {}
};
enum class A22Choice : i32 { First = 1, Second = 2 };

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22Members, "a22.Members");
CYSIGYR_DECLARE_TYPE_NAME(A22Choice, "a22.Choice");

namespace {

/// Registers `describe` and checks that it is refused with a message that has each of `words`.
template <typename Describe>
[[nodiscard]] bool isRefused(Describe describe, std::initializer_list<std::string_view> words) {
    TypeRegistry registry;
    const cysokl::Status status = reflectInto<A22Members>(registry, "a22.Members", describe);
    if (status.code() != cysokl::ErrorCode::InvalidArgument || registry.typeCount() != 0) {
        return false;
    }
    const std::string message(status.message());
    for (const std::string_view word : words) {
        if (message.find(word) == std::string::npos) {
            std::fprintf(stderr, "  message: %s\n", message.c_str());
            return false;
        }
    }
    return true;
}

using A22MembersBuilder = TypeBuilder<A22Members>;

} // namespace

CYSIGYR_TEST(A2_TwoMembersOfOneNameOrIdAreRefused) {
    CYSIGYR_CHECK(isRefused(
        [](A22MembersBuilder& type) {
            type.field<&A22Members::a>("value");
            type.field<&A22Members::b>("value");
        },
        {"a22.Members", "fields", "\"value\""}));
    CYSIGYR_CHECK(isRefused( // the same name again, with an id of its own
        [](A22MembersBuilder& type) {
            type.field<&A22Members::a>("value", 1);
            type.field<&A22Members::b>("value", 2);
        },
        {"a22.Members", "fields", "\"value\""}));
    CYSIGYR_CHECK(isRefused(
        [](A22MembersBuilder& type) {
            type.field<&A22Members::a>("a", 7);
            type.field<&A22Members::b>("b", 7);
        },
        {"a22.Members", "\"a\"", "\"b\"", "id", "7"}));
    CYSIGYR_CHECK(isRefused(
        [](A22MembersBuilder& type) { // overloads
            type.method<static_cast<void (A22Members::*)()>(&A22Members::run)>("run");
            type.method<&A22Members::stop>("stop");
            type.method<static_cast<void (A22Members::*)(i32)>(&A22Members::run)>("run", {"times"});
        },
        {"a22.Members", "methods", "\"run\""}));
    CYSIGYR_CHECK(isRefused(
        [](A22MembersBuilder& type) {
            type.signal<&A22Members::onA>("onChange");
            type.signal<&A22Members::onB>("onChange");
        },
        {"a22.Members", "signals", "\"onChange\""}));

    TypeRegistry registry;
    EnumBuilder<A22Choice> choice("a22.Choice");
    choice.value("First", A22Choice::First).value("First", A22Choice::Second);
    const cysokl::Status refused = registry.registerEnum(std::move(choice).build());
    CYSIGYR_CHECK(refused.code() == cysokl::ErrorCode::InvalidArgument && registry.enumCount() == 0);
    CYSIGYR_CHECK(std::string(refused.message()).find("a22.Choice") != std::string::npos);
}

CYSIGYR_TEST(A2_DistinctMembersAreAccepted) {
    TypeRegistry registry;
    CYSIGYR_CHECK(reflectInto<A22Members>(registry, "a22.Members", [](A22MembersBuilder& type) {
                      type.field<&A22Members::a>("a", 1);
                      type.field<&A22Members::b>("b", 2);
                      type.method<static_cast<void (A22Members::*)()>(&A22Members::run)>("run");
                      type.method<static_cast<void (A22Members::*)(i32)>(&A22Members::run)>("runTimes");
                      type.signal<&A22Members::onA>("onA");
                      type.signal<&A22Members::onB>("onB");
                  }).ok());
    // Two names for one enum value are an alias, not a mistake.
    EnumBuilder<A22Choice> choice("a22.Choice");
    choice.value("First", A22Choice::First).value("Default", A22Choice::First).value("Second", A22Choice::Second);
    CYSIGYR_CHECK(registry.registerEnum(std::move(choice).build()).ok());
}

CYSIGYR_TEST(A2_StaticDeclarationSaysWhyItWasRefused) {
    GlobalRegistryScope scope(GlobalRegistryScope::Declarations::Skip);
    const detail::StaticTypeRegistrar<A22Members> declared(kDefaultModuleId, "a22.Members", [](A22MembersBuilder& type) {
        type.field<&A22Members::a>("value");
        type.field<&A22Members::b>("value");
    });
    const auto failures = scope.registry().staticRegistrationFailures();
    CYSIGYR_REQUIRE(failures.size() == 1);
    CYSIGYR_CHECK(failures.front().rfind("a22.Members: ", 0) == 0);
    CYSIGYR_CHECK(failures.front().find("\"value\"") != std::string::npos);
}

// ---------------------------------------------------------------------------------------------------
// B6: an integer out of an enum's range was truncated to another value of it
// ---------------------------------------------------------------------------------------------------

namespace {

enum class A22U8 : u8 { Zero = 0, FortyFour = 44, Last = 255 };
enum class A22I8 : i8 { Lowest = -128, Zero = 0 };
enum class A22U32 : u32 { Zero = 0 };
enum class A22U64 : u64 { Zero = 0, Huge = 0x8000'0000'0000'0005ull };
enum class A22Bool : bool { No = false, Yes = true };

struct A22EnumOwner {
    A22U8 mode = A22U8::Last;
    A22U8 called = A22U8::Zero;
    void setMode(A22U8 v) { called = v; }
};

template <typename E>
[[nodiscard]] bool outOfRange(const Variant& value) {
    return value.extract<E>().status().code() == cysokl::ErrorCode::OutOfRange;
}

template <typename E, typename V>
[[nodiscard]] bool isEnum(const Variant& value, V expected) {
    const auto extracted = value.extract<E>();
    return extracted.ok() && extracted.value() == static_cast<E>(expected);
}

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22U8, "a22.U8");
CYSIGYR_DECLARE_TYPE_NAME(A22I8, "a22.I8");
CYSIGYR_DECLARE_TYPE_NAME(A22U32, "a22.U32");
CYSIGYR_DECLARE_TYPE_NAME(A22U64, "a22.U64");
CYSIGYR_DECLARE_TYPE_NAME(A22Bool, "a22.Bool");
CYSIGYR_DECLARE_TYPE_NAME(A22EnumOwner, "a22.EnumOwner");

CYSIGYR_TEST(B6_IntegerOutOfAnEnumsRangeIsRefused) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22EnumOwner>(registry, "a22.EnumOwner", [](TypeBuilder<A22EnumOwner>& type) {
                        type.field<&A22EnumOwner::mode>("mode");
                        type.method<&A22EnumOwner::setMode>("setMode", {"mode"});
                    }).ok());
    A22EnumOwner object;
    const AnyMutView view = AnyMutView::from(object);
    CYSIGYR_CHECK(registry.setField(view, "mode", Variant(i32{300})).code() == cysokl::ErrorCode::OutOfRange);
    CYSIGYR_CHECK(object.mode == A22U8::Last);
    const Variant args[] = {Variant(300.0)};
    CYSIGYR_CHECK(registry.invoke(view, "setMode", args).status().code() == cysokl::ErrorCode::OutOfRange);
    CYSIGYR_CHECK(object.called == A22U8::Zero);

    CYSIGYR_CHECK(outOfRange<A22U8>(Variant(i32{256})) && outOfRange<A22U8>(Variant(i32{-1})));
    CYSIGYR_CHECK(outOfRange<A22I8>(Variant(i32{128})) && outOfRange<A22I8>(Variant(i64{-129})));
    CYSIGYR_CHECK(outOfRange<A22U32>(Variant(u64{1} << 32)) && outOfRange<A22U32>(Variant(~u64{0})));
    CYSIGYR_CHECK(outOfRange<A22U64>(Variant(i32{-1})));
    CYSIGYR_CHECK(outOfRange<A22Bool>(Variant(i32{2})));

    // An enum value of the right type, with a number that is not (from C, or a script runtime).
    const Variant tagged = Variant::fromEnum(TypeId::of<A22U8>(), 300);
    CYSIGYR_CHECK(outOfRange<A22U8>(tagged));
    CYSIGYR_CHECK(!tagged.tryGet<A22U8>().has_value());
}

CYSIGYR_TEST(B6_ValuesInRangeStillPass) {
    CYSIGYR_CHECK(isEnum<A22U8>(Variant(i32{44}), 44) && isEnum<A22U8>(Variant(u64{255}), 255));
    CYSIGYR_CHECK(isEnum<A22U8>(Variant(i32{7}), 7)); // no value of that name: the range is what is checked
    CYSIGYR_CHECK(isEnum<A22U8>(Variant(44.0), 44) && isEnum<A22U8>(Variant::fromValue(A22U8::Last), 255));
    CYSIGYR_CHECK(isEnum<A22I8>(Variant(i32{-128}), -128) && isEnum<A22Bool>(Variant(i32{1}), true));
    CYSIGYR_CHECK(isEnum<A22U32>(Variant(u64{0xFFFF'FFFFu}), 0xFFFF'FFFFu));
    // Above the largest i64: refused before, although the enum has it.
    CYSIGYR_CHECK(isEnum<A22U64>(Variant(u64{0x8000'0000'0000'0005ull}), A22U64::Huge));
    CYSIGYR_CHECK(isEnum<A22U64>(Variant::fromValue(A22U64::Huge), A22U64::Huge));
}

// ---------------------------------------------------------------------------------------------------
// B7: a signal emitted with arguments of the wrong types reached nobody, and the call succeeded
// ---------------------------------------------------------------------------------------------------

namespace {

struct A22Payload { // too large for a Variant: boxed
    f64 values[6] = {1, 2, 3, 4, 5, 6};
    static inline int copies = 0;
    A22Payload() = default;
    A22Payload(const A22Payload& other) noexcept {
        std::copy(std::begin(other.values), std::end(other.values), std::begin(values));
        ++copies;
    }
    A22Payload& operator=(const A22Payload&) = default;
};

struct A22Emitter {
    Signal<i32> onNumber;
    Signal<std::string, u8> onText;
    Signal<A22Payload> onPayload;
    Signal<> onNothing;
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22Payload, "a22.Payload");
CYSIGYR_DECLARE_TYPE_NAME(A22Emitter, "a22.Emitter");

namespace {

void describeEmitter(TypeBuilder<A22Emitter>& type) {
    type.signal<&A22Emitter::onNumber>("onNumber", {"value"});
    type.signal<&A22Emitter::onText>("onText", {"text", "level"});
    type.signal<&A22Emitter::onPayload>("onPayload", {"payload"});
    type.signal<&A22Emitter::onNothing>("onNothing");
}

} // namespace

CYSIGYR_TEST(B7_EmittingWithArgumentsThatDoNotConvertFails) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Emitter>(registry, "a22.Emitter", &describeEmitter).ok());
    A22Emitter object;
    const AnyView view = AnyView::from(object);
    using cysokl::ErrorCode;

    const Variant text[] = {Variant("not a number")};
    CYSIGYR_CHECK(registry.emitSignal(view, "onNumber", text).code() == ErrorCode::InvalidArgument); // no listener yet
    int typed = 0;
    int raw = 0;
    object.onNumber.connect([&](i32) { ++typed; });
    object.onNumber.connectRaw([](void* count, cysokl::Span<const Variant>) noexcept { ++*static_cast<int*>(count); },
                               &raw);
    CYSIGYR_CHECK(registry.emitSignal(view, "onNumber", text).code() == ErrorCode::InvalidArgument);
    const Variant tooLarge[] = {Variant(i64{1} << 40)};
    CYSIGYR_CHECK(registry.emitSignal(view, "onNumber", tooLarge).code() == ErrorCode::OutOfRange);
    CYSIGYR_CHECK(typed == 0 && raw == 0); // nobody, not only the typed listeners

    // The second argument counts too.
    const Variant badLevel[] = {Variant("text"), Variant(i32{300})};
    CYSIGYR_CHECK(registry.emitSignal(view, "onText", badLevel).code() == ErrorCode::OutOfRange);
    const Variant badText[] = {Variant(i32{1}), Variant(i32{3})};
    CYSIGYR_CHECK(registry.emitSignal(view, "onText", badText).code() == ErrorCode::InvalidArgument);
    const Variant notPayload[] = {Variant::fromPtr(&object)};
    CYSIGYR_CHECK(registry.emitSignal(view, "onPayload", notPayload).code() == ErrorCode::InvalidArgument);
}

CYSIGYR_TEST(B7_ArgumentsThatConvertStillReachTheListeners) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Emitter>(registry, "a22.Emitter", &describeEmitter).ok());
    A22Emitter object;
    const AnyView view = AnyView::from(object);
    i32 number = 0;
    std::string text;
    f64 last = 0.0;
    int nothing = 0;
    object.onNumber.connect([&](i32 v) { number = v; });
    object.onText.connect([&](const std::string& t, u8 level) { text = t + std::to_string(level); });
    object.onNothing.connect([&]() { ++nothing; });

    const Variant real[] = {Variant(7.0)};
    CYSIGYR_CHECK(registry.emitSignal(view, "onNumber", real).ok() && number == 7);
    const Variant level[] = {Variant("level "), Variant(3.0)};
    CYSIGYR_CHECK(registry.emitSignal(view, "onText", level).ok() && text == "level 3");
    CYSIGYR_CHECK(registry.emitSignal(view, "onNothing").ok() && nothing == 1);

    // The check copies nothing: only the listener's own conversion does.
    const A22Payload payload;
    const Variant boxed[] = {Variant::fromConstPtr(&payload)};
    A22Payload::copies = 0;
    CYSIGYR_CHECK(registry.emitSignal(view, "onPayload", boxed).ok());
    CYSIGYR_CHECK(A22Payload::copies == 0);
    object.onPayload.connect([&](const A22Payload& p) { last = p.values[5]; });
    CYSIGYR_CHECK(registry.emitSignal(view, "onPayload", boxed).ok() && last == 6.0);
}

// ---------------------------------------------------------------------------------------------------
// B8: a field id used again by a derived type hides the base's field, and nothing said so
// ---------------------------------------------------------------------------------------------------

namespace {

struct A22Left {
    i32 left = 1;
    i32 shared = 2;
};
struct A22Right {
    i32 right = 3;
};
struct A22Both : A22Left, A22Right {
    i32 own = 4;
    i32 shared = 5;
};
struct A22Below : A22Both {
    i32 below = 6;
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22Left, "a22.Left");
CYSIGYR_DECLARE_TYPE_NAME(A22Right, "a22.Right");
CYSIGYR_DECLARE_TYPE_NAME(A22Both, "a22.Both");
CYSIGYR_DECLARE_TYPE_NAME(A22Below, "a22.Below");

CYSIGYR_TEST(B8_FieldIdsSharedWithABaseAreReported) {
    TypeRegistry registry;
    const auto has = [&](std::initializer_list<std::string_view> words) {
        for (const std::string& line : registry.fieldIdCollisions()) {
            if (std::all_of(words.begin(), words.end(),
                            [&](std::string_view w) { return line.find(w) != std::string::npos; })) {
                return true;
            }
        }
        return false;
    };
    // Registered before its bases: they are looked at when the question is asked.
    CYSIGYR_REQUIRE(reflectInto<A22Both>(registry, "a22.Both", [](TypeBuilder<A22Both>& type) {
                        type.base<A22Left>();
                        type.base<A22Right>();
                        type.field<&A22Both::own>("own", 1);
                        type.field<&A22Both::shared>("shared", 9);
                    }).ok());
    CYSIGYR_CHECK(registry.fieldIdCollisions().empty());
    CYSIGYR_REQUIRE(reflectInto<A22Left>(registry, "a22.Left", [](TypeBuilder<A22Left>& type) {
                        type.field<&A22Left::left>("left", 1);
                        type.field<&A22Left::shared>("shared", 9);
                    }).ok());
    CYSIGYR_CHECK(registry.fieldIdCollisions().size() == 1); // "shared" is hidden by its name too: C++'s rule
    CYSIGYR_CHECK(has({"a22.Both", "\"own\"", "a22.Left", "\"left\"", "1"}));

    // Two bases, and a type further down that adds nothing to what is already said.
    CYSIGYR_REQUIRE(reflectInto<A22Right>(registry, "a22.Right", [](TypeBuilder<A22Right>& type) {
                        type.field<&A22Right::right>("right", 9);
                    }).ok());
    CYSIGYR_REQUIRE(reflectInto<A22Below>(registry, "a22.Below", [](TypeBuilder<A22Below>& type) {
                        type.base<A22Both>();
                        type.field<&A22Below::below>("below", 2);
                    }).ok());
    CYSIGYR_CHECK(registry.fieldIdCollisions().size() == 2);
    CYSIGYR_CHECK(has({"a22.Both", "\"shared\"", "a22.Right", "\"right\"", "9"}));

    // What the collision does: the id reaches the derived field, the name still reaches the base's.
    const A22Both object;
    CYSIGYR_CHECK(registry.getField(AnyView::from(object), FieldId{1}).value().tryGet<i32>() == 4);
    CYSIGYR_CHECK(registry.getField(AnyView::from(object), "left").value().tryGet<i32>() == 1);
}

// ---------------------------------------------------------------------------------------------------
// B9: what EnumMeta::formatValue writes, fromString did not read back
// ---------------------------------------------------------------------------------------------------

namespace {

enum class A22Flags8 : u8 { None = 0, A = 1, B = 2 };
enum class A22Flags32 : i32 { None = 0, A = 1, Top = std::numeric_limits<i32>::min() };
enum class A22Flags64 : u64 { None = 0, A = 1, Top = 0x8000'0000'0000'0000ull };
enum class A22Plain : i16 { Zero = 0, One = 1 };

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22Flags8, "a22.Flags8");
CYSIGYR_DECLARE_TYPE_NAME(A22Flags32, "a22.Flags32");
CYSIGYR_DECLARE_TYPE_NAME(A22Flags64, "a22.Flags64");
CYSIGYR_DECLARE_TYPE_NAME(A22Plain, "a22.Plain");

CYSIGYR_TEST(B9_EnumTextWithNumbersIsReadBack) {
    EnumBuilder<A22Flags8> builder8("a22.Flags8");
    builder8.value("None", A22Flags8::None).value("A", A22Flags8::A).value("B", A22Flags8::B).bitflags();
    const EnumMeta flags8 = std::move(builder8).build();
    EnumBuilder<A22Flags32> builder32("a22.Flags32");
    builder32.value("A", A22Flags32::A).value("Top", A22Flags32::Top).bitflags();
    const EnumMeta flags32 = std::move(builder32).build();
    EnumBuilder<A22Flags64> builder64("a22.Flags64");
    builder64.value("A", A22Flags64::A).value("Top", A22Flags64::Top).bitflags();
    const EnumMeta flags64 = std::move(builder64).build();
    EnumBuilder<A22Plain> builderPlain("a22.Plain");
    builderPlain.value("Zero", A22Plain::Zero).value("One", A22Plain::One);
    const EnumMeta plain = std::move(builderPlain).build();

    CYSIGYR_CHECK(flags8.formatValue(9) == "A | 8" && flags8.fromString("A | 8") == 9);
    const auto comesBack = [](const EnumMeta& meta, i64 value) {
        const std::string text = meta.formatValue(value);
        if (meta.fromString(text) == value) {
            return true;
        }
        std::fprintf(stderr, "  %s: \"%s\" is not read back\n", meta.canonicalName.c_str(), text.c_str());
        return false;
    };
    for (i64 value = 0; value < 256; ++value) {
        CYSIGYR_CHECK(comesBack(flags8, value));
    }
    for (const i64 value : {i64{0}, i64{1}, i64{6}, i64{-1}, i64{std::numeric_limits<i32>::min()},
                            i64{std::numeric_limits<i32>::max()}, i64{std::numeric_limits<i32>::min()} + 9}) {
        CYSIGYR_CHECK(comesBack(flags32, value));
        CYSIGYR_CHECK(comesBack(flags64, value));
    }
    CYSIGYR_CHECK(comesBack(flags64, std::numeric_limits<i64>::min() + 9));
    // Without flags, a number stands for an enumerator, or for nothing: a file cannot bring in an undeclared value.
    CYSIGYR_CHECK(comesBack(plain, 0) && comesBack(plain, 1));
    CYSIGYR_CHECK(plain.fromString("1") == 1 && plain.fromString(" 0 ") == 0);
    CYSIGYR_CHECK(!plain.fromString("7").has_value() && !plain.fromString("-1").has_value());

    // A number is held to the size of the enum, as B6 does for a Variant.
    for (const char* text : {"256", "-1", "A | 256", "18446744073709551616", "99999999999999999999999"}) {
        CYSIGYR_CHECK(!flags8.fromString(text).has_value());
    }
    CYSIGYR_CHECK(!flags32.fromString("2147483648").has_value() && !flags32.fromString("-2147483649").has_value());
    CYSIGYR_CHECK(!flags64.fromString("18446744073709551616").has_value());
    // Still no reading of anything else.
    for (const char* text : {"", " ", "A |", "| 1", "8x", "0x8", "1.5", "+1", "- 1", "C", "A | C"}) {
        CYSIGYR_CHECK(!flags8.fromString(text).has_value());
    }
    CYSIGYR_CHECK(!plain.fromString("One | 1").has_value()); // not flags
}

// ---------------------------------------------------------------------------------------------------
// B9: ScriptDebugGate::close from the thread it holds waited for itself
// ---------------------------------------------------------------------------------------------------

namespace {

/// Run in a process of its own (main): the panic ends it. Its message is what the test looks for (CMakeLists.txt).
/// An assert handler would not see it in a DLL build, where the script DLL may hold its own copy of CySokl.
int closeGateFromAParkedThread(bool fromInspectionTask) {
    std::signal(SIGABRT, [](int) { std::_Exit(0); }); // a crash is a failure for ctest, whatever was printed
    ScriptDebugGate gate;
    std::thread debugger;
    if (fromInspectionTask) {
        debugger = std::thread([&] {
            while (!gate.isStopped(1)) {
                std::this_thread::yield();
            }
            (void)gate.runOnStoppedThread(1, [&] { gate.close(); });
        });
    }
    (void)gate.park(1, [&] {
        if (!fromInspectionTask) {
            gate.close();
        }
    });
    if (debugger.joinable()) {
        debugger.join();
    }
    return 0;
}

} // namespace

// What the panic says to do instead.
CYSIGYR_TEST(B9_AParkedThreadCanAbortEveryThread) {
    ScriptDebugGate gate;
    const auto waitUntilStopped = [&](usize count) {
        while (gate.stoppedCount() != count) {
            std::this_thread::yield();
        }
    };
    ScriptDebugAction first = ScriptDebugAction::Continue;
    ScriptDebugAction second = ScriptDebugAction::Continue;
    std::thread one([&] { first = gate.park(1); });
    std::thread two([&] { second = gate.park(2); });
    waitUntilStopped(2);
    bool resumed = false;
    CYSIGYR_CHECK(gate.runOnStoppedThread(1, [&] {
                          resumed = gate.resume(kAllScriptThreads, ScriptDebugAction::Abort).ok();
                      }).ok());
    CYSIGYR_CHECK(resumed);
    gate.close(); // from here: waits for both
    CYSIGYR_CHECK(gate.isClosed() && gate.stoppedCount() == 0);
    one.join();
    two.join();
    CYSIGYR_CHECK(first == ScriptDebugAction::Abort && second == ScriptDebugAction::Abort);
}

// ---------------------------------------------------------------------------------------------------
// B1: a parameter of type T& received a copy, and what the method wrote there was lost
// ---------------------------------------------------------------------------------------------------

namespace {

struct A22Small { // held in a Variant
    i32 x = 1;
};
struct A22Large { // boxed on the heap by a Variant
    f64 values[4] = {1, 2, 3, 4};
    std::string name = "caller";
};
struct A22LargeChild : A22Large {};
enum class A22State : u8 { Idle = 0, Busy = 1 };

struct A22Filler {
    Signal<A22Large&, i32&> onVisit;
    i32 calls = 0;

    void fillSmall(A22Small& out) { ++calls, out.x = 42; }
    void fillLarge(A22Large& out) { ++calls, out.name = "written by the method, on the caller's object"; }
    void fillBoth(A22Large& first, A22Small& second) { ++calls, first.name = "first", second.x = 2; }
    static void fillPlain(i32& i, f32& f, bool& b, std::string& s, cysokl::String& t, A22State& e, Vec3f& v) {
        i = 7, f = 0.5f, b = true, s = "seven", t = "sept", e = A22State::Busy, v = Vec3f{1.0f, 2.0f, 3.0f};
    }
    static void fillList(cysokl::Vector<f32>& list, ScriptCallable& callable) {
        list.push_back(1.5f);
        callable = ScriptFunction<i32()>([] { return 3; }).callable();
    }
    static void addOne(i32& count) { ++count; }
    static i32 readBoth(const A22Large& large, A22Small small) { return static_cast<i32>(large.name.size()) + small.x; }
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(A22Small, "a22.Small");
CYSIGYR_DECLARE_TYPE_NAME(A22Large, "a22.Large");
CYSIGYR_DECLARE_TYPE_NAME(A22LargeChild, "a22.LargeChild");
CYSIGYR_DECLARE_TYPE_NAME(A22State, "a22.State");
CYSIGYR_DECLARE_TYPE_NAME(A22Filler, "a22.Filler");

namespace {

void describeFiller(TypeBuilder<A22Filler>& type) {
    type.method<&A22Filler::fillSmall>("fillSmall", {"out"});
    type.method<&A22Filler::fillLarge>("fillLarge", {"out"});
    type.method<&A22Filler::fillBoth>("fillBoth", {"first", "second"});
    type.method<&A22Filler::fillPlain>("fillPlain");
    type.method<&A22Filler::fillList>("fillList");
    type.method<&A22Filler::addOne>("addOne", {"count"}).paramDefault(0, Variant(1));
    type.method<&A22Filler::readBoth>("readBoth", {"large", "small"});
    type.signal<&A22Filler::onVisit>("onVisit", {"large", "count"});
}

} // namespace

CYSIGYR_TEST(B1_AReferenceParameterIsTheCallersObject) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Filler>(registry, "a22.Filler", &describeFiller).ok());
    A22Filler filler;
    const auto self = AnyMutView::from(filler);

    A22Small small;
    const Variant toSmall[] = {Variant::fromPtr(&small)};
    CYSIGYR_CHECK(registry.invoke(self, "fillSmall", toSmall).ok() && small.x == 42);
    A22Large large;
    const Variant toLarge[] = {Variant::fromPtr(&large)};
    CYSIGYR_CHECK(registry.invoke(self, "fillLarge", toLarge).ok());
    CYSIGYR_CHECK(large.name == "written by the method, on the caller's object");

    i32 i = 0;
    f32 f = 0.0f;
    bool b = false;
    std::string s;
    cysokl::String t;
    A22State e = A22State::Idle;
    Vec3f v{};
    const Variant plain[] = {Variant::fromPtr(&i), Variant::fromPtr(&f), Variant::fromPtr(&b), Variant::fromPtr(&s),
                             Variant::fromPtr(&t), Variant::fromPtr(&e), Variant::fromPtr(&v)};
    CYSIGYR_CHECK(registry.invokeStatic(TypeId::of<A22Filler>(), "fillPlain", plain).ok());
    CYSIGYR_CHECK(i == 7 && f == 0.5f && b && s == "seven" && t.view() == "sept" && e == A22State::Busy && v.z == 3.0f);

    cysokl::Vector<f32> list;
    ScriptCallable callable;
    const Variant containers[] = {Variant::fromPtr(&list), Variant::fromPtr(&callable)};
    CYSIGYR_CHECK(registry.invokeStatic(TypeId::of<A22Filler>(), "fillList", containers).ok());
    CYSIGYR_CHECK(list.size() == 1 && ScriptFunction<i32()>(callable)().valueOr(0) == 3);
}

CYSIGYR_TEST(B1_WhatCannotBeWrittenBackIsRefused) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Filler>(registry, "a22.Filler", &describeFiller).ok());
    A22Filler filler;
    const auto refused = [&](const char* method, std::initializer_list<Variant> args) {
        const auto result = registry.invoke(AnyMutView::from(filler), method,
                                            cysokl::Span<const Variant>(args.begin(), args.size()));
        return result.status().code() == cysokl::ErrorCode::InvalidArgument;
    };
    A22Small small;
    A22Large large;
    A22LargeChild child;
    // A value of its own, an object that may only be read, another type, nothing.
    CYSIGYR_CHECK(refused("fillSmall", {Variant::fromValue(small)}));
    CYSIGYR_CHECK(refused("fillLarge", {Variant::fromValue(large)}));
    CYSIGYR_CHECK(refused("fillSmall", {Variant::fromConstPtr(&small)}));
    CYSIGYR_CHECK(refused("fillLarge", {Variant::fromConstPtr(&large)}));
    CYSIGYR_CHECK(refused("fillLarge", {Variant::fromPtr(&small)}));
    CYSIGYR_CHECK(refused("fillLarge", {Variant::fromPtr(&child)}));
    CYSIGYR_CHECK(refused("fillLarge", {Variant::fromPtr(static_cast<A22Large*>(nullptr))}));
    CYSIGYR_CHECK(refused("fillLarge", {Variant()}));
    // One argument that does not fit: the method is not called, so the other object does not change either.
    CYSIGYR_CHECK(refused("fillBoth", {Variant::fromPtr(&large), Variant::fromValue(small)}));
    CYSIGYR_CHECK(filler.calls == 0 && small.x == 1 && large.name == "caller");

    i32 i = 0;
    f32 f = 0.0f;
    bool b = false;
    std::string s;
    cysokl::String t;
    A22State e = A22State::Idle;
    Vec3f v{};
    const Variant whole[] = {Variant::fromPtr(&i), Variant::fromPtr(&f), Variant::fromPtr(&b), Variant::fromPtr(&s),
                             Variant::fromPtr(&t), Variant::fromPtr(&e), Variant::fromPtr(&v)};
    const Variant values[] = {Variant(1),   Variant(1.0f),         Variant(true), Variant("text"),
                              Variant("t"), Variant::fromValue(e), Variant(v)};
    for (usize at = 0; at < std::size(whole); ++at) { // what a script gives: a number, a text...
        Variant args[std::size(whole)];
        std::copy(std::begin(whole), std::end(whole), args);
        args[at] = values[at];
        CYSIGYR_CHECK(registry.invokeStatic(TypeId::of<A22Filler>(), "fillPlain", args).status().code() ==
                      cysokl::ErrorCode::InvalidArgument);
    }
    CYSIGYR_CHECK(i == 0 && s.empty());
    // A default value is a value too.
    CYSIGYR_CHECK(registry.invokeStatic(TypeId::of<A22Filler>(), "addOne", {}).status().code() ==
                  cysokl::ErrorCode::InvalidArgument);

    // Parameters that only read take what they took.
    const Variant byValue[] = {Variant::fromValue(large), Variant::fromValue(small)};
    const Variant byConstView[] = {Variant::fromConstPtr(&large), Variant::fromPtr(&small)};
    CYSIGYR_CHECK(registry.invokeStatic(TypeId::of<A22Filler>(), "readBoth", byValue).value().tryGet<i32>() == 7);
    CYSIGYR_CHECK(registry.invokeStatic(TypeId::of<A22Filler>(), "readBoth", byConstView).value().tryGet<i32>() == 7);
}

CYSIGYR_TEST(B1_AScriptFunctionWritesToItsCallersObject) {
    const ScriptFunction<i32(A22Large&, A22Small&, i32&, std::string&)> fill =
        [](A22Large& large, A22Small& small, i32& number, std::string& text) {
            large.name = "large", small.x = 5, number += 10, text += "!";
            return number;
        };
    A22Large large;
    A22Small small;
    i32 number = 1;
    std::string text = "text";
    CYSIGYR_CHECK(fill(large, small, number, text).valueOr(0) == 11);
    CYSIGYR_CHECK(large.name == "large" && small.x == 5 && number == 11 && text == "text!");

    // A callable that promises to write, called with an object that may only be read.
    const ScriptFunction<void(A22Large&)> writer = [](A22Large& out) { out.name = "written"; };
    const ScriptFunction<void(const A22Large&)> asReader(writer.callable());
    CYSIGYR_CHECK(asReader(large).status().code() == cysokl::ErrorCode::InvalidArgument && large.name == "large");
}

CYSIGYR_TEST(B1_EveryListenerOfASignalSeesTheEmittersObject) {
    TypeRegistry registry;
    CYSIGYR_REQUIRE(reflectInto<A22Filler>(registry, "a22.Filler", &describeFiller).ok());
    A22Filler filler;
    filler.onVisit.connect([](A22Large& large, i32& count) { large.name += "-one", ++count; });
    filler.onVisit.connect([](A22Large& large, i32& count) { large.name += "-two", ++count; });
    struct Raw {
        static void visit(void*, cysokl::Span<const Variant> args) noexcept { // as a script runtime does
            if (A22Large* large = args[0].tryGet<A22Large*>().value_or(nullptr)) {
                large->name += "-raw";
            }
        }
    };
    filler.onVisit.connectRaw(&Raw::visit);
    A22Large large;
    i32 count = 0;
    filler.onVisit.emit(large, count);
    CYSIGYR_CHECK(large.name == "caller-one-two-raw" && count == 2);

    const auto self = AnyView::from(filler);
    const Variant objects[] = {Variant::fromPtr(&large), Variant::fromPtr(&count)};
    CYSIGYR_CHECK(registry.emitSignal(self, "onVisit", objects).ok());
    CYSIGYR_CHECK(large.name == "caller-one-two-raw-one-two-raw" && count == 4);
    const Variant number[] = {Variant::fromPtr(&large), Variant(count)};
    CYSIGYR_CHECK(registry.emitSignal(self, "onVisit", number).code() == cysokl::ErrorCode::InvalidArgument);
    const Variant readOnly[] = {Variant::fromConstPtr(&large), Variant::fromPtr(&count)};
    CYSIGYR_CHECK(registry.emitSignal(self, "onVisit", readOnly).code() == cysokl::ErrorCode::InvalidArgument);
    CYSIGYR_CHECK(count == 4);
}

int main(int argc, char** argv) {
    if (argc > 1) {
        return closeGateFromAParkedThread(std::string_view(argv[1]) == "--close-gate-from-task");
    }
    const int code = cysigyr::test::runAll("CySigyr.Audit20261222Regression");
    if (gThreadsStuck) {
        std::fflush(nullptr);
        std::_Exit(1);
    }
    return code;
}
