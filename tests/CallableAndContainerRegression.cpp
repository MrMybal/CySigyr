// CySigyr - CallableAndContainerRegression.cpp
// 0.2 contract additions on the reflection side:
//   - ScriptCallable / VariantKind::Callable: sizeof(Variant) == 32, copies without allocation, reference counting,
//     invalidation (InvalidState), identity comparison;
//   - ScriptFunction<R(Args...)>: C++ lambdas as callables, typed calls, parameters and return values of reflected
//     methods (ParamMeta::callable, MethodMeta::returnCallable);
//   - `const T&` parameters of boxed types bound in place (no copy);
//   - synthetic container types (cysokl::Vector / cysokl::HashMap): TypeMeta with SequenceOps / MapOps / BoxingOps,
//     FieldMeta::map, schema export;
//   - script attributes (script.name, script.hidden, deprecated, ...) and TypeFlags::Namespace.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"

#include <atomic>
#include <cstdlib>
#include <new>
#include <string>
#include <thread>
#include <vector>

// ---------------------------------------------------------------------------------------------------
// Allocation counter: every global operator new of this executable goes through here.
// ---------------------------------------------------------------------------------------------------
namespace {
std::atomic<long long> gAllocations{0};
} // namespace

void* operator new(std::size_t size) {
    gAllocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size != 0 ? size : 1)) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    gAllocations.fetch_add(1, std::memory_order_relaxed);
    return std::malloc(size != 0 ? size : 1);
}
void* operator new[](std::size_t size, const std::nothrow_t& tag) noexcept { return ::operator new(size, tag); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

using namespace cysigyr;

namespace {

/// Large enough to be boxed on the heap; counts its copies.
struct Heavy {
    static inline int copies = 0;
    f64 values[6] = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0};

    Heavy() = default;
    Heavy(const Heavy& other) {
        ++copies;
        for (int i = 0; i < 6; ++i) {
            values[i] = other.values[i];
        }
    }
    Heavy& operator=(const Heavy& other) {
        ++copies;
        for (int i = 0; i < 6; ++i) {
            values[i] = other.values[i];
        }
        return *this;
    }

    [[nodiscard]] f64 sum() const noexcept {
        f64 s = 0.0;
        for (const f64 v : values) {
            s += v;
        }
        return s;
    }
};

struct EventSource {
    ScriptFunction<i32(i32)> callback;
    i32 lastResult = 0;

    void setCallback(ScriptFunction<i32(i32)> cb) { callback = std::move(cb); }
    i32 fire(i32 value) {
        lastResult = callback(value).valueOr(-1);
        return lastResult;
    }
    ScriptFunction<i32(i32)> makeDoubler() { return [](i32 v) { return v * 2; }; }
    f64 weigh(const Heavy& heavy) { return heavy.sum(); }
};

struct Inventory {
    cysokl::HashMap<std::string, i32> counts;
    cysokl::Vector<f32> weights;
};

struct Pos {
    f32 x = 0.0f;
    f32 y = 0.0f;
};

struct MathLib {};

struct DestroyCounter {
    static inline int destroyed = 0;
    i32 value = 0;
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(Heavy, "test.Heavy");
CYSIGYR_DECLARE_TYPE_NAME(EventSource, "test.EventSource");
CYSIGYR_DECLARE_TYPE_NAME(Inventory, "test.Inventory");
CYSIGYR_DECLARE_TYPE_NAME(Pos, "test.Pos");
CYSIGYR_DECLARE_TYPE_NAME(MathLib, "test.math");

namespace {

const ScriptCallableOps kCounterOps{
    [](void* target, cysokl::Span<const Variant> args) noexcept -> cysokl::Result<Variant> {
        auto* counter = static_cast<DestroyCounter*>(target);
        counter->value += args.size() > 0 ? args[0].extract<i32>().valueOr(0) : 1;
        return Variant(counter->value);
    },
    [](void* target) noexcept {
        ++DestroyCounter::destroyed;
        delete static_cast<DestroyCounter*>(target);
    },
    [](const void*) noexcept -> std::string_view { return "test counter"; },
};

} // namespace

CYSIGYR_TEST(VariantKeepsItsSizeAndCallablesCopyWithoutAllocating) {
    static_assert(sizeof(Variant) == 32, "sizeof(Variant) must stay 32");
    static_assert(sizeof(ScriptCallable) == sizeof(void*));

    DestroyCounter::destroyed = 0;
    auto made = ScriptCallable::create(kCounterOps, new DestroyCounter{});
    CYSIGYR_REQUIRE(made.ok());
    ScriptCallable callable = std::move(made).value();
    CYSIGYR_CHECK(callable.isValid());
    CYSIGYR_CHECK(callable.useCount() == 1);
    CYSIGYR_CHECK(callable.describe() == "test counter");

    const long long before = gAllocations.load();
    {
        const Variant v(callable);
        CYSIGYR_CHECK(v.kind() == VariantKind::Callable);
        CYSIGYR_CHECK(v.typeId() == TypeId::of<ScriptCallable>());
        CYSIGYR_CHECK(callable.useCount() == 2);
        Variant copy = v;
        CYSIGYR_CHECK(callable.useCount() == 3);
        Variant moved = std::move(copy);
        CYSIGYR_CHECK(callable.useCount() == 3);
        CYSIGYR_CHECK(moved == v);
        Variant args[] = {Variant(i32{5})};
        auto r = moved.tryGet<ScriptCallable>()->call(args);
        CYSIGYR_CHECK(r.ok() && r.value().tryGet<i32>() == 5);
    }
    CYSIGYR_CHECK(gAllocations.load() == before);
    CYSIGYR_CHECK(callable.useCount() == 1);

    // Another callable over another target is a different value.
    auto other = ScriptCallable::create(kCounterOps, new DestroyCounter{});
    CYSIGYR_REQUIRE(other.ok());
    CYSIGYR_CHECK(!(Variant(callable) == Variant(other.value())));

    // Null callable -> Void; Void extracts to an empty callable.
    CYSIGYR_CHECK(Variant(ScriptCallable{}).isVoid());
    auto empty = Variant().extract<ScriptCallable>();
    CYSIGYR_CHECK(empty.ok() && empty.value().isNull());
    CYSIGYR_CHECK(Variant(i32{1}).extract<ScriptCallable>().failed());

    // Invalidation: every handle refuses further calls; the target lives until the last handle goes.
    const ScriptCallable keep = callable;
    callable.invalidate();
    CYSIGYR_CHECK(!keep.isValid());
    CYSIGYR_CHECK(keep.call({}).code() == cysokl::ErrorCode::InvalidState);
    CYSIGYR_CHECK(DestroyCounter::destroyed == 0);
    callable = ScriptCallable{};
    CYSIGYR_CHECK(DestroyCounter::destroyed == 0);
    other = ScriptCallable{};
    CYSIGYR_CHECK(DestroyCounter::destroyed == 1);
}

CYSIGYR_TEST(CallableReferenceCountIsThreadSafe) {
    DestroyCounter::destroyed = 0;
    auto made = ScriptCallable::create(kCounterOps, new DestroyCounter{});
    CYSIGYR_REQUIRE(made.ok());
    const Variant shared(std::move(made).value());
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&shared] {
            for (int i = 0; i < 2000; ++i) {
                const Variant copy = shared;
                CYSIGYR_CHECK(copy.kind() == VariantKind::Callable);
            }
        });
    }
    for (std::thread& th : threads) {
        th.join();
    }
    CYSIGYR_CHECK(shared.tryGet<ScriptCallable>()->useCount() == 2); // `shared` + the temporary returned by tryGet
    CYSIGYR_CHECK(DestroyCounter::destroyed == 0);
}

CYSIGYR_TEST(ScriptFunctionWrapsCppAndBindsArguments) {
    ScriptFunction<i32(i32, i32)> add = [](i32 a, i32 b) { return a + b; };
    CYSIGYR_REQUIRE(add.isValid());
    CYSIGYR_CHECK(add(2, 3).value() == 5);

    std::string seen;
    ScriptFunction<void(const std::string&)> print = [&seen](const std::string& s) { seen = s; };
    CYSIGYR_CHECK(print(std::string("hello")).ok());
    CYSIGYR_CHECK(seen == "hello");

    // A boxed `const T&` argument travels as a view and binds in place: no copy at all.
    Heavy heavy;
    Heavy::copies = 0;
    ScriptFunction<f64(const Heavy&)> weigh = [](const Heavy& h) { return h.sum(); };
    CYSIGYR_CHECK(weigh(heavy).value() == 21.0);
    CYSIGYR_CHECK(Heavy::copies == 0);

    // Wrong argument count through the untyped handle.
    Variant one[] = {Variant(i32{1})};
    CYSIGYR_CHECK(add.callable().call(one).code() == cysokl::ErrorCode::InvalidArgument);

    // Round trip through a Variant, and an invalidated function.
    const Variant boxed = Variant::fromValue(add);
    CYSIGYR_CHECK(boxed.kind() == VariantKind::Callable);
    auto back = boxed.extract<ScriptFunction<i32(i32, i32)>>();
    CYSIGYR_REQUIRE(back.ok());
    CYSIGYR_CHECK(back.value() == add);
    add.callable().invalidate();
    CYSIGYR_CHECK(back.value()(1, 1).code() == cysokl::ErrorCode::InvalidState);

    // Signature metadata.
    const CallableSignature& sig = ScriptFunction<f32(i32, const std::string&)>::signature();
    CYSIGYR_CHECK(sig.returnTypeId == TypeId::of<f32>());
    CYSIGYR_CHECK(sig.paramCount == 2);
    CYSIGYR_CHECK(sig.params()[1] == TypeId::of<std::string>());
    CYSIGYR_CHECK(TypeId::of<ScriptFunction<void()>>() == TypeId::of<ScriptCallable>());
}

#if CYSIGYR_WITH_SCRIPT_BINDINGS
CYSIGYR_TEST(ReflectedMethodsTakeAndReturnCallables) {
    TypeRegistry reg;
    ModuleRegistrationScope scope(reg, ModuleId::fromName("CallableModule"), /*autoUnregister=*/false);
    CYSIGYR_REQUIRE(scope.reflect<Heavy>("test.Heavy", [](auto&) {}).ok());
    CYSIGYR_REQUIRE(scope.reflect<EventSource>("test.EventSource", [](auto& type) {
        type.template method<&EventSource::setCallback>("setCallback", {"cb"}).flags(MethodFlags::ScriptCallable);
        type.template method<&EventSource::fire>("fire", {"value"}).flags(MethodFlags::ScriptCallable);
        type.template method<&EventSource::makeDoubler>("makeDoubler").flags(MethodFlags::ScriptCallable);
        type.template method<&EventSource::weigh>("weigh", {"heavy"}).flags(MethodFlags::ScriptCallable);
    }).ok());

    const TypeMeta* meta = reg.findType("test.EventSource");
    CYSIGYR_REQUIRE(meta != nullptr);
    const MethodMeta* setCb = meta->findMethod("setCallback");
    CYSIGYR_REQUIRE(setCb != nullptr && setCb->params.size() == 1);
    CYSIGYR_CHECK(setCb->params[0].typeId == TypeId::of<ScriptCallable>());
    CYSIGYR_REQUIRE(setCb->params[0].callable != nullptr);
    CYSIGYR_CHECK(setCb->params[0].callable->returnTypeId == TypeId::of<i32>());
    CYSIGYR_CHECK(setCb->params[0].callable->paramCount == 1);
    const MethodMeta* maker = meta->findMethod("makeDoubler");
    CYSIGYR_REQUIRE(maker != nullptr);
    CYSIGYR_CHECK(maker->returnTypeId == TypeId::of<ScriptCallable>());
    CYSIGYR_CHECK(maker->returnCallable != nullptr && maker->returnCallable->paramCount == 1);

    // A "script" hands a callable to C++, which calls it later.
    EventSource source;
    auto scriptClosure = makeScriptCallable([](cysokl::Span<const Variant> args) -> cysokl::Result<Variant> {
        return Variant(args[0].extract<i32>().valueOr(0) + 100);
    });
    CYSIGYR_REQUIRE(scriptClosure.ok());
    Variant cbArgs[] = {Variant(scriptClosure.value())};
    CYSIGYR_CHECK(reg.invoke(AnyMutView::from(source), "setCallback", cbArgs).ok());
    Variant fireArgs[] = {Variant(i32{7})};
    auto fired = reg.invoke(AnyMutView::from(source), "fire", fireArgs);
    CYSIGYR_CHECK(fired.ok() && fired.value().tryGet<i32>() == 107);

    // The script unloads: the runtime invalidates the closure, C++ gets an error instead of a crash.
    scriptClosure.value().invalidate();
    CYSIGYR_CHECK(source.fire(1) == -1);

    // C++ hands a callable to a "script".
    auto doubler = reg.invoke(AnyMutView::from(source), "makeDoubler", {});
    CYSIGYR_REQUIRE(doubler.ok() && doubler.value().kind() == VariantKind::Callable);
    Variant dArgs[] = {Variant(i32{21})};
    auto doubled = doubler.value().tryGet<ScriptCallable>()->call(dArgs);
    CYSIGYR_CHECK(doubled.ok() && doubled.value().tryGet<i32>() == 42);

    // `const Heavy&` from a pointer view and from a heap box: bound in place, never copied by the thunk.
    Heavy heavy;
    Heavy::copies = 0;
    Variant viewArgs[] = {Variant::fromConstPtr(&heavy)};
    auto w1 = reg.invoke(AnyMutView::from(source), "weigh", viewArgs);
    CYSIGYR_CHECK(w1.ok() && w1.value().tryGet<f64>() == 21.0);
    Variant boxArgs[] = {Variant::fromValue(heavy)};
    const int afterBoxing = Heavy::copies;
    auto w2 = reg.invoke(AnyMutView::from(source), "weigh", boxArgs);
    CYSIGYR_CHECK(w2.ok() && w2.value().tryGet<f64>() == 21.0);
    CYSIGYR_CHECK(afterBoxing == 1);
    CYSIGYR_CHECK(Heavy::copies == afterBoxing);

    // Schema: the callable signatures are exported.
    const std::string json = SchemaExporter::exportJson(reg);
    CYSIGYR_CHECK(json.find("\"callable\"") != std::string::npos);
    CYSIGYR_CHECK(json.find("\"returnCallable\"") != std::string::npos);
}
#endif

CYSIGYR_TEST(ContainerTypesAreDeclaredAndOperable) {
    TypeRegistry reg;
    ModuleRegistrationScope scope(reg, ModuleId::fromName("ContainerModule"), /*autoUnregister=*/false);
    CYSIGYR_REQUIRE(scope.reflect<Inventory>("test.Inventory", [](auto& type) {
        type.template field<&Inventory::counts>("counts", 1);
        type.template field<&Inventory::weights>("weights", 2);
    }).ok());
    static_cast<void>(reg.registerStaticDeclarations());

    const TypeMeta* mapType = reg.findType("cysokl.HashMap<string,i32>");
    CYSIGYR_REQUIRE(mapType != nullptr);
    CYSIGYR_CHECK(cysokl::hasAny(mapType->flags, TypeFlags::Map));
    CYSIGYR_REQUIRE(mapType->map != nullptr);
    CYSIGYR_CHECK(mapType->map->keyTypeId == TypeId::of<std::string>());
    CYSIGYR_CHECK(mapType->map->valueTypeId == TypeId::of<i32>());
    CYSIGYR_CHECK(mapType->boxing != nullptr);

    const TypeMeta* vecType = reg.findType("cysokl.Vector<f32>");
    CYSIGYR_REQUIRE(vecType != nullptr);
    CYSIGYR_CHECK(cysokl::hasAny(vecType->flags, TypeFlags::Sequence));
    CYSIGYR_CHECK(vecType->sequence != nullptr && vecType->sequence->elementTypeId == TypeId::of<f32>());

    const TypeMeta* inv = reg.findType("test.Inventory");
    CYSIGYR_REQUIRE(inv != nullptr);
    const FieldMeta* counts = inv->findField("counts");
    CYSIGYR_REQUIRE(counts != nullptr && counts->map != nullptr);
    const MapOps& ops = *counts->map;

    Inventory inventory;
    auto view = reg.fieldView(AnyMutView::from(inventory), "counts");
    CYSIGYR_REQUIRE(view.ok());
    void* map = view.value().rawPtr();
    CYSIGYR_CHECK(ops.insertOrAssign(map, Variant("sword"), Variant(i32{2})).ok());
    CYSIGYR_CHECK(ops.insertOrAssign(map, Variant("shield"), Variant(i32{1})).ok());
    CYSIGYR_CHECK(ops.insertOrAssign(map, Variant("sword"), Variant(i32{3})).ok());
    CYSIGYR_CHECK(ops.insertOrAssign(map, Variant(i32{4}), Variant(i32{1})).code() ==
                  cysokl::ErrorCode::InvalidArgument);
    CYSIGYR_CHECK(ops.size(map) == 2);
    CYSIGYR_CHECK(inventory.counts.size() == 2);

    // Lookup from a string view: no allocation.
    const long long before = gAllocations.load();
    const AnyView sword = ops.at(AnyView::fromRaw(map, mapType->id), Variant("sword"));
    CYSIGYR_CHECK(gAllocations.load() == before);
    CYSIGYR_REQUIRE(sword.isValid());
    CYSIGYR_CHECK(*static_cast<const i32*>(sword.rawPtr()) == 3);
    CYSIGYR_CHECK(ops.find(map, Variant("missing")) == nullptr);

    i32 total = 0;
    usize visited = 0;
    ops.forEach(map, [&](const void*, const void* value) {
        total += *static_cast<const i32*>(value);
        ++visited;
        return true;
    });
    CYSIGYR_CHECK(visited == 2 && total == 4);
    ops.forEachMut(map, [](const void*, void* value) {
        *static_cast<i32*>(value) *= 10;
        return true;
    });
    CYSIGYR_CHECK(*inventory.counts.find(std::string("shield")) == 10);
    CYSIGYR_CHECK(ops.erase(map, Variant("shield")));
    CYSIGYR_CHECK(!ops.erase(map, Variant("shield")));
    ops.clear(map);
    CYSIGYR_CHECK(ops.size(map) == 0);

    // Boxing: copy or move a container into a Variant.
    inventory.weights.push_back(1.5f);
    const Variant boxed = vecType->boxCopy(AnyView::from(inventory.weights));
    const auto* copy = boxed.tryView<cysokl::Vector<f32>>();
    CYSIGYR_REQUIRE(copy != nullptr);
    CYSIGYR_CHECK(copy->size() == 1 && (*copy)[0] == 1.5f);
    const Variant moved = vecType->boxMove(AnyMutView::from(inventory.weights));
    CYSIGYR_CHECK(moved.tryView<cysokl::Vector<f32>>() != nullptr);

    // Schema export of the synthetic types.
    const std::string json = SchemaExporter::exportJson(reg);
    CYSIGYR_CHECK(json.find("\"cysokl.HashMap<string,i32>\"") != std::string::npos);
    CYSIGYR_CHECK(json.find("\"map\"") != std::string::npos);
    CYSIGYR_CHECK(json.find("\"sequence\"") != std::string::npos);
}

CYSIGYR_TEST(TypesBoxThroughTheirMeta) {
    TypeRegistry reg;
    ModuleRegistrationScope scope(reg, ModuleId::fromName("BoxModule"), /*autoUnregister=*/false);
    CYSIGYR_REQUIRE(scope.reflect<Pos>("test.Pos", [](auto& type) {
        type.template field<&Pos::x>("x", 1);
        type.template field<&Pos::y>("y", 2);
    }).ok());
    CYSIGYR_REQUIRE(scope.reflect<Heavy>("test.Heavy", [](auto&) {}).ok());

    const Pos pos{1.0f, 2.0f};
    const Variant small = reg.findType("test.Pos")->boxCopy(AnyView::from(pos));
    CYSIGYR_CHECK(small.typeId() == TypeId::of<Pos>());
    CYSIGYR_REQUIRE(small.tryView<Pos>() != nullptr);
    CYSIGYR_CHECK(small.tryView<Pos>()->y == 2.0f);

    Heavy heavy;
    heavy.values[0] = 10.0;
    const Variant big = reg.findType("test.Heavy")->boxCopy(AnyView::from(heavy));
    CYSIGYR_CHECK(big.kind() == VariantKind::HeapObject);
    CYSIGYR_REQUIRE(big.tryView<Heavy>() != nullptr);
    CYSIGYR_CHECK(big.tryView<Heavy>()->values[0] == 10.0);
    CYSIGYR_CHECK(big.tryView<Pos>() == nullptr);

    // extract<T> copies out of a pointer view of the exact type.
    auto copied = Variant::fromConstPtr(&pos).extract<Pos>();
    CYSIGYR_CHECK(copied.ok() && copied.value().x == 1.0f);
}

#if CYSIGYR_WITH_SCRIPT_BINDINGS
CYSIGYR_TEST(ScriptAttributesAndNamespacesAreExported) {
    TypeRegistry reg;
    ModuleRegistrationScope scope(reg, ModuleId::fromName("AttrModule"), /*autoUnregister=*/false);
    CYSIGYR_REQUIRE(scope.reflect<Pos>("test.Pos", [](auto& type) {
        type.scriptAttribute(script_attr::kName, "Vector2");
        type.template field<&Pos::x>("x", 1).scriptAttribute(script_attr::kName, "X");
        type.template field<&Pos::y>("y", 2)
            .scriptAttribute(script_attr::kDeprecated)
            .scriptAttribute(script_attr::kDeprecatedSince, "0.2")
            .scriptAttribute(script_attr::kDeprecatedReplacement, "X");
    }).ok());
    CYSIGYR_REQUIRE(scope.reflect<MathLib>("test.math", [](auto& type) {
        type.flags(TypeFlags::Namespace).scriptAttribute(script_attr::kLibrary, "math");
    }).ok());

    const TypeMeta* pos = reg.findType("test.Pos");
    CYSIGYR_REQUIRE(pos != nullptr);
    CYSIGYR_CHECK(pos->scriptAttributes.scriptName("Pos") == "Vector2");
    CYSIGYR_CHECK(pos->findField("x")->scriptAttributes.scriptName("x") == "X");
    const FieldMeta* y = pos->findField("y");
    CYSIGYR_CHECK(y->scriptAttributes.isDeprecated());
    CYSIGYR_CHECK(y->scriptAttributes.get(script_attr::kDeprecatedSince) == "0.2");
    CYSIGYR_CHECK(!y->scriptAttributes.isHidden());
    CYSIGYR_CHECK(pos->findField("x")->scriptAttributes.size() == 1);

    const TypeMeta* math = reg.findType("test.math");
    CYSIGYR_REQUIRE(math != nullptr);
    CYSIGYR_CHECK(cysokl::hasAny(math->flags, TypeFlags::Namespace));
    CYSIGYR_CHECK(math->scriptAttributes.get(script_attr::kLibrary) == "math");

    // Copies of the metadata keep their attributes.
    const TypeMeta copy = *pos;
    CYSIGYR_CHECK(copy.scriptAttributes.scriptName("Pos") == "Vector2");

    const std::string json = SchemaExporter::exportJson(reg);
    CYSIGYR_CHECK(json.find("\"scriptAttributes\"") != std::string::npos);
    CYSIGYR_CHECK(json.find("\"Vector2\"") != std::string::npos);
    CYSIGYR_CHECK(json.find("\"deprecated.since\"") != std::string::npos ||
                  json.find(script_attr::kDeprecatedSince) != std::string::npos);
}
#endif

int main() { return cysigyr::test::runAll("CySigyr.CallableAndContainerRegression"); }
