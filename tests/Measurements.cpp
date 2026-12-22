// CySigyr - Measurements.cpp
// Jalon 3 hot-path latency (ns/op) & strict zero-allocation proof for:
//   - Variant SBO copy/construct (f32, DVec3, Name, Uuid)
//   - FieldMeta::get / FieldMeta::set
//   - MethodMeta::invoke (direct & with default arg)
//   - Signal::emit to dynamic raw listener
//   - TypeRegistry dispatch by name / id through a 3-level inheritance chain
//   - Callables: Variant copy, ScriptCallable::call, ScriptFunction call
//   - TypeRegistry dispatch from 1, 4 and 8 threads at once, each on an object of its own
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/CySigyr.h"
#include "cysigyr/Macros.h"
#include "cysokl/memory/AlignedAlloc.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

namespace {

std::atomic<cysigyr::usize> gAllocs{0};

void* countingAlloc(cysokl::usize size, cysokl::usize alignment, void*) noexcept {
    gAllocs.fetch_add(1, std::memory_order_relaxed);
#if defined(_WIN32)
    return _aligned_malloc(size, alignment);
#else
    void* p = nullptr;
    if (posix_memalign(&p, alignment, size) != 0) {
        return nullptr;
    }
    return p;
#endif
}

void countingFree(void* ptr, void*) noexcept {
    if (ptr == nullptr) {
        return;
    }
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    std::free(ptr);
#endif
}

struct BenchComponent {
    cysigyr::f32 hp = 100.0f;
    cysigyr::DVec3 pos{1.0, 2.0, 3.0};
    cysigyr::Signal<cysigyr::f32> onPulse;

    cysigyr::f32 addHp(cysigyr::f32 delta, cysigyr::f32 scale = 1.0f) noexcept {
        hp += delta * scale;
        return hp;
    }
};

// 3-level hierarchy for TypeRegistry dispatch (member resolution walks the bases).
struct BenchBase {
    cysigyr::i32 b0 = 0, b1 = 1, b2 = 2, b3 = 3, b4 = 4, b5 = 5;
    cysigyr::i32 baseValue() const noexcept { return b5; }
};
struct BenchMid : BenchBase {
    cysigyr::i32 m0 = 0, m1 = 1, m2 = 2, m3 = 3, m4 = 4, m5 = 5;
};
struct BenchLeaf : BenchMid {
    cysigyr::i32 l0 = 0, l1 = 1, l2 = 2, l3 = 3, l4 = 4, l5 = 5;
};

} // namespace

CYSIGYR_REFLECT(BenchBase, "bench.Base") {
    type.field<&BenchBase::b0>("b0");
    type.field<&BenchBase::b1>("b1");
    type.field<&BenchBase::b2>("b2");
    type.field<&BenchBase::b3>("b3");
    type.field<&BenchBase::b4>("b4");
    type.field<&BenchBase::b5>("b5");
    type.method<&BenchBase::baseValue>("baseValue");
}

CYSIGYR_REFLECT(BenchMid, "bench.Mid") {
    type.base<BenchBase>();
    type.field<&BenchMid::m0>("m0");
    type.field<&BenchMid::m1>("m1");
    type.field<&BenchMid::m2>("m2");
    type.field<&BenchMid::m3>("m3");
    type.field<&BenchMid::m4>("m4");
    type.field<&BenchMid::m5>("m5");
}

CYSIGYR_REFLECT(BenchLeaf, "bench.Leaf") {
    type.base<BenchMid>();
    type.field<&BenchLeaf::l0>("l0");
    type.field<&BenchLeaf::l1>("l1");
    type.field<&BenchLeaf::l2>("l2");
    type.field<&BenchLeaf::l3>("l3");
    type.field<&BenchLeaf::l4>("l4");
    type.field<&BenchLeaf::l5>("l5");
}

CYSIGYR_REFLECT(BenchComponent, "bench.Component") {
    type.field<&BenchComponent::hp>("hp", 1);
    type.field<&BenchComponent::pos>("pos", 2);
    type.method<&BenchComponent::addHp>("addHp", {"delta", "scale"})
        .paramDefault(1, cysigyr::Variant(1.0f));
    type.signal<&BenchComponent::onPulse>("onPulse", {"value"});
}

using Clock = std::chrono::steady_clock;

template <typename Fn>
static bool runBench(const char* label, cysigyr::u64 iters, Fn&& fn) {
    // Warmup
    for (cysigyr::u64 i = 0; i < 1000; ++i) {
        fn();
    }
    const cysigyr::usize allocsBefore = gAllocs.load(std::memory_order_relaxed);
    const auto t0 = Clock::now();
    for (cysigyr::u64 i = 0; i < iters; ++i) {
        fn();
    }
    const auto t1 = Clock::now();
    const cysigyr::usize allocsAfter = gAllocs.load(std::memory_order_relaxed);
    const double nsTotal = std::chrono::duration<double, std::nano>(t1 - t0).count();
    const double nsPerOp = nsTotal / static_cast<double>(iters);
    const cysigyr::usize deltaAllocs = allocsAfter - allocsBefore;
    std::printf("  %-36s : %6.2f ns/op  (%llu iters, heap allocs: %zu)\n", label, nsPerOp,
                static_cast<unsigned long long>(iters), deltaAllocs);
    return deltaAllocs == 0;
}

/// Every thread runs `fn(object)` on a BenchLeaf of its own; prints the time of one call, as each thread sees it
/// (the best of a few rounds: whatever else the machine runs only adds to it). Without contention it is the same
/// whatever the number of threads.
template <typename Fn>
static void runThreadsBench(const char* label, const Fn& fn) {
    constexpr cysigyr::u64 kItersPerThread = 200'000;
    constexpr int kRounds = 5;
    std::printf("  %-36s :", label);
    for (const unsigned threadCount : {1u, 4u, 8u}) {
        double best = 0.0;
        for (int round = 0; round < kRounds; ++round) {
            std::atomic<unsigned> ready{0};
            std::atomic<bool> go{false};
            std::vector<double> nsPerOp(threadCount, 0.0);
            std::vector<std::thread> threads;
            for (unsigned t = 0; t < threadCount; ++t) {
                threads.emplace_back([&, t]() {
                    BenchLeaf leaf{};
                    for (int i = 0; i < 1000; ++i) {
                        fn(leaf);
                    }
                    ready.fetch_add(1);
                    while (!go.load(std::memory_order_acquire)) {
                    }
                    const auto t0 = Clock::now();
                    for (cysigyr::u64 i = 0; i < kItersPerThread; ++i) {
                        fn(leaf);
                    }
                    nsPerOp[t] = std::chrono::duration<double, std::nano>(Clock::now() - t0).count() /
                                 static_cast<double>(kItersPerThread);
                });
            }
            while (ready.load() != threadCount) {
                std::this_thread::yield();
            }
            go.store(true, std::memory_order_release);
            double mean = 0.0;
            for (unsigned t = 0; t < threadCount; ++t) {
                threads[t].join();
                mean += nsPerOp[t] / threadCount;
            }
            best = round == 0 || mean < best ? mean : best;
        }
        std::printf("  %u thread%s %6.1f ns", threadCount, threadCount > 1 ? "s" : " ", best);
    }
    std::printf("\n");
}

int main() {
    cysokl::AllocatorHooks hooks{};
    hooks.allocate = &countingAlloc;
    hooks.deallocate = &countingFree;
    cysokl::setAllocatorHooks(&hooks);

    using namespace cysigyr;
    GlobalRegistryScope registry;
    TypeRegistry& reg = TypeRegistry::global();
    const TypeMeta* meta = reg.findType<BenchComponent>();
    if (meta == nullptr) {
        std::fprintf(stderr, "BenchComponent not registered\n");
        return 1;
    }

    const FieldMeta* hpField = meta->findField("hp");
    const FieldMeta* posField = meta->findField("pos");
    const MethodMeta* addHpMethod = meta->findMethod("addHp");
    const SignalMeta* pulseSignal = meta->findSignal("onPulse");

    BenchComponent comp{};
    AnyMutView view = AnyMutView::from(comp);
    AnyView constView = view.asConst();

    volatile f64 sink = 0.0;
    f64 listenerAcc = 0.0;
    auto conn = pulseSignal->connectRaw(
        view,
        [](void* ud, cysokl::Span<const Variant> args) noexcept {
            *static_cast<f64*>(ud) += args[0].tryGet<f32>().value_or(0.0f);
        },
        &listenerAcc);
    if (conn.failed()) {
        std::fprintf(stderr, "Signal connect failed\n");
        return 1;
    }

    constexpr u64 kIters = 500'000;
    std::printf("[cysigyr] Hot-path latency & zero-allocation benchmark:\n");

    bool allZeroAlloc = true;

    const Variant vNewHp(99.5f);
    const Variant vNewPos(DVec3{4.0, 5.0, 6.0});
    const Variant args2[2] = {Variant(0.5f), Variant(2.0f)};
    const Variant args1[1] = {Variant(0.5f)};
    const Variant sigArg[1] = {Variant(1.25f)};

    allZeroAlloc &= runBench("FieldMeta::get (f32)", kIters, [&]() {
        auto r = hpField->get(constView);
        sink = sink + static_cast<f64>(r.value().tryGet<f32>().value_or(0.0f));
    });

    allZeroAlloc &= runBench("FieldMeta::set (f32)", kIters, [&]() {
        hpField->set(view, vNewHp).ignore();
    });

    allZeroAlloc &= runBench("FieldMeta::get (DVec3 24B SBO)", kIters, [&]() {
        auto r = posField->get(constView);
        sink = sink + r.value().tryGet<DVec3>().value_or(DVec3{}).x;
    });

    allZeroAlloc &= runBench("FieldMeta::set (DVec3 24B SBO)", kIters, [&]() {
        posField->set(view, vNewPos).ignore();
    });

    allZeroAlloc &= runBench("MethodMeta::invoke (2 args)", kIters, [&]() {
        auto r = addHpMethod->invoke(view, args2);
        sink = sink + static_cast<f64>(r.value().tryGet<f32>().value_or(0.0f));
    });

    allZeroAlloc &= runBench("MethodMeta::invoke (default arg)", kIters, [&]() {
        auto r = addHpMethod->invoke(view, args1);
        sink = sink + static_cast<f64>(r.value().tryGet<f32>().value_or(0.0f));
    });

    allZeroAlloc &= runBench("Signal::emit (typed -> raw listener)", kIters, [&]() {
        comp.onPulse.emit(1.25f);
    });

    allZeroAlloc &= runBench("SignalMeta::emit (dynamic -> raw)", kIters, [&]() {
        pulseSignal->emit(constView, sigArg).ignore();
    });

    pulseSignal->disconnect(view, conn.value()).ignore();

    // --- Callables (0.2): copies are an atomic increment, calls bind on the stack ------------------------
    const ScriptFunction<i32(i32, i32)> addFn = [](i32 a, i32 b) { return a + b; };
    const Variant callableVariant(addFn.callable());
    const Variant callArgs[2] = {Variant(i32{20}), Variant(i32{22})};
    allZeroAlloc &= runBench("Variant copy (Callable)", kIters, [&]() {
        const Variant copy = callableVariant;
        sink = sink + static_cast<f64>(copy.kind() == VariantKind::Callable ? 1 : 0);
    });
    allZeroAlloc &= runBench("ScriptCallable::call (C++ lambda, 2 args)", kIters, [&]() {
        auto r = addFn.callable().call(callArgs);
        sink = sink + static_cast<f64>(r.value().tryGet<i32>().value_or(0));
    });
    allZeroAlloc &= runBench("ScriptFunction<i32(i32,i32)> call", kIters, [&]() {
        sink = sink + static_cast<f64>(addFn(20, 22).valueOr(0));
    });

    // --- TypeRegistry dispatch (lookup + call) --------------------------------------------------------
    BenchLeaf leaf{};
    const AnyMutView leafView = AnyMutView::from(leaf);
    const AnyView leafConst = leafView.asConst();
    const FieldLookupResult b5Lookup = reg.findFieldRecursive(TypeId::of<BenchLeaf>(), "b5");
    const MethodLookupResult baseValueLookup = reg.findMethodRecursive(TypeId::of<BenchLeaf>(), "baseValue");
    if (!b5Lookup || !baseValueLookup) {
        std::fprintf(stderr, "Bench hierarchy lookup failed\n");
        return 1;
    }
    const FieldId b5Id = b5Lookup.field->id;
    const MethodId baseValueId = baseValueLookup.method->id;

    allZeroAlloc &= runBench("Registry::getField (own, name)", kIters, [&]() {
        auto r = reg.getField(leafConst, "l5");
        sink = sink + static_cast<f64>(r.value().tryGet<i32>().value_or(0));
    });
    allZeroAlloc &= runBench("Registry::getField (2 bases up, name)", kIters, [&]() {
        auto r = reg.getField(leafConst, "b5");
        sink = sink + static_cast<f64>(r.value().tryGet<i32>().value_or(0));
    });
    allZeroAlloc &= runBench("Registry::getField (2 bases up, id)", kIters, [&]() {
        auto r = reg.getField(leafConst, b5Id);
        sink = sink + static_cast<f64>(r.value().tryGet<i32>().value_or(0));
    });
    allZeroAlloc &= runBench("Registry::setField (2 bases up, name)", kIters, [&]() {
        reg.setField(leafView, "b4", Variant(i32{7})).ignore();
    });
    allZeroAlloc &= runBench("Registry::invoke (2 bases up, name)", kIters, [&]() {
        auto r = reg.invokeConst(leafConst, "baseValue");
        sink = sink + static_cast<f64>(r.value().tryGet<i32>().value_or(0));
    });
    allZeroAlloc &= runBench("Registry::invoke (2 bases up, id)", kIters, [&]() {
        auto r = reg.invokeConst(leafConst, baseValueId);
        sink = sink + static_cast<f64>(r.value().tryGet<i32>().value_or(0));
    });
    allZeroAlloc &= runBench("Registry::fieldView (2 bases up, name)", kIters, [&]() {
        auto r = reg.fieldView(leafConst, "b5");
        const i32* value = r.ok() ? r.value().tryAs<i32>() : nullptr;
        sink = sink + static_cast<f64>(value != nullptr ? *value : 0);
    });
    allZeroAlloc &= runBench("Registry::castToBase (2 levels)", kIters, [&]() {
        const AnyView baseView = reg.castToBase(leafConst, TypeId::of<BenchBase>());
        sink = sink + (baseView.isValid() ? 1.0 : 0.0);
    });

    std::printf("[cysigyr] Dispatch from several threads (%u logical cores), time of one call:\n",
                std::thread::hardware_concurrency());
    runThreadsBench("Registry::getField (own, name)", [&](BenchLeaf& object) {
        const auto r = reg.getField(AnyView::from(object), "l5");
        object.l0 += r.value().tryGet<i32>().value_or(0);
    });
    runThreadsBench("Registry::getField (2 bases up, id)", [&](BenchLeaf& object) {
        const auto r = reg.getField(AnyView::from(object), b5Id);
        object.l0 += r.value().tryGet<i32>().value_or(0);
    });
    runThreadsBench("Registry::setField (2 bases up, name)", [&](BenchLeaf& object) {
        reg.setField(AnyMutView::from(object), "b4", Variant(object.l0)).ignore();
    });
    runThreadsBench("Registry::invoke (2 bases up, id)", [&](BenchLeaf& object) {
        const auto r = reg.invokeConst(AnyView::from(object), baseValueId);
        object.l0 += r.value().tryGet<i32>().value_or(0);
    });

    if (!allZeroAlloc) {
        std::fprintf(stderr, "FAIL: unexpected heap allocation on hot path!\n");
        return 1;
    }
    std::printf("[cysigyr] Zero-allocation invariant verified (sink=%.1f, listener=%.1f)\n",
                static_cast<double>(sink), listenerAcc);
    return 0;
}
