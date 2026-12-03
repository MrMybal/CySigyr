// CySigyr - Contracts.cpp
// Jalon 0 contract verification:
//   - Variant SBO 32-byte ABI & zero-allocation guarantee for primitives, Name, Uuid, EntityHandle,
//     Vec2f/3f/4f, Quatf, DVec3 (24B), string_view, short OwnedString, Enum, TypedPtr, InlinePod
//   - Heap fallback for long strings (> 23B) and large / non-trivial objects (> 16B)
//   - Stable XXH64 TypeId (explicit canonical names, never typeid(T).name())
//   - AnyView / AnyMutView zero-copy contracts
//   - BitFlags, EditorMeta, SerializationMeta, AttributeSet, Version check
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"
#include "cysokl/memory/AlignedAlloc.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <string>

namespace {

std::atomic<cysigyr::usize> gAllocCount{0};
std::atomic<cysigyr::usize> gFreeCount{0};

void* trackingAlloc(cysokl::usize size, cysokl::usize alignment, void*) noexcept {
    gAllocCount.fetch_add(1, std::memory_order_relaxed);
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

void trackingFree(void* ptr, void*) noexcept {
    if (ptr == nullptr) {
        return;
    }
    gFreeCount.fetch_add(1, std::memory_order_relaxed);
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    std::free(ptr);
#endif
}

struct SmallCustomPod {
    cysigyr::u32 a = 0;
    cysigyr::u32 b = 0;
    cysigyr::f64 c = 0.0;
    friend constexpr bool operator==(const SmallCustomPod&, const SmallCustomPod&) noexcept = default;
};
static_assert(sizeof(SmallCustomPod) == 16 && std::is_trivially_copyable_v<SmallCustomPod>);

struct LargeCustomObj {
    cysigyr::u64 data[8]{};
    cysigyr::i32 tag = 0;
    friend bool operator==(const LargeCustomObj& a, const LargeCustomObj& b) noexcept {
        if (a.tag != b.tag) {
            return false;
        }
        for (int i = 0; i < 8; ++i) {
            if (a.data[i] != b.data[i]) {
                return false;
            }
        }
        return true;
    }
};

enum class SampleDamageKind : cysigyr::i32 {
    Physical = 0,
    Fire = 1,
    Cold = 2,
};

struct AdlNamedStruct {
    int x = 0;
};

[[maybe_unused]] constexpr std::string_view cysigyrCanonicalTypeName(cysigyr::TypeTag<AdlNamedStruct>) noexcept {
    return "test.AdlNamedStruct";
}

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(SmallCustomPod, "test.SmallCustomPod");
CYSIGYR_DECLARE_TYPE_NAME(LargeCustomObj, "test.LargeCustomObj");
CYSIGYR_DECLARE_TYPE_NAME(SampleDamageKind, "test.SampleDamageKind");

using namespace cysigyr;

CYSIGYR_TEST(VersionAndAbiSizes) {
    CYSIGYR_CHECK(linkedVersion() == kCySigyrVersion);
    CYSIGYR_CHECK(std::string_view(versionString()) == "0.1.0");
    static_assert(sizeof(Variant) == 32);
    static_assert(alignof(Variant) == 8);
    static_assert(sizeof(AnyView) == 16);
    static_assert(sizeof(AnyMutView) == 16);
    static_assert(sizeof(TypeId) == 8);
    static_assert(sizeof(ModuleId) == 8);
    static_assert(sizeof(FieldId) == 4);
    static_assert(sizeof(MethodId) == 8);
    static_assert(sizeof(SignalId) == 8);
    static_assert(sizeof(EntityHandle) == 8);
}

CYSIGYR_TEST(StableXxh64TypeIds) {
    // Must match CySokl XXH64 of canonical string literally (never compiler typeid(T).name()).
    constexpr TypeId f32Id = TypeId::of<f32>();
    static_assert(f32Id.value() == cysokl::xxh64("f32"));
    static_assert(TypeId::of<DVec3>().value() == cysokl::xxh64("cysigyr.DVec3"));
    static_assert(TypeId::of<SmallCustomPod>() == TypeId::fromName("test.SmallCustomPod"));
    static_assert(TypeId::of<AdlNamedStruct>() == TypeId::fromName("test.AdlNamedStruct"));
    static_assert(TypeId::of<const SmallCustomPod&>() == TypeId::of<SmallCustomPod>());

    CYSIGYR_CHECK(f32Id.isValid());
    CYSIGYR_CHECK(!TypeId{}.isValid());
    CYSIGYR_CHECK(!TypeId::fromName("").isValid());
    CYSIGYR_CHECK(TypeId::fromName("game.HealthComponent").value() == cysokl::xxh64("game.HealthComponent"));
    CYSIGYR_CHECK(ModuleId::fromName("MyGameplayDll").value() == cysokl::xxh64("MyGameplayDll"));
    CYSIGYR_CHECK(MethodId::fromName("takeDamage").value() == cysokl::xxh64("takeDamage"));
    CYSIGYR_CHECK(SignalId::fromName("onDamaged").value() == cysokl::xxh64("onDamaged"));
    CYSIGYR_CHECK(FieldId(1).value() == 1u);
    CYSIGYR_CHECK(FieldId::fromName("hp").isValid());
}

CYSIGYR_TEST(VariantSboZeroAllocAndRoundTrip) {
    // Prime CySokl's Name table before measuring allocations for Variant itself.
    const cysokl::Name sampleName("spine_03");
    const cysokl::Uuid sampleUuid = cysokl::Uuid::fromString("6ba7b810-9dad-11d1-80b4-00c04fd430c8");
    const EntityHandle sampleEntity(0x1122334455667788ull);
    const DVec3 sampleDVec{1.25, -2.5, 42.75};
    const SmallCustomPod samplePod{7u, 99u, 3.14159};
    SmallCustomPod targetObj{1u, 2u, 3.0};

    const usize allocBefore = gAllocCount.load(std::memory_order_relaxed);
    {
        Variant vVoid;
        CYSIGYR_CHECK(vVoid.isVoid());
        CYSIGYR_CHECK(!vVoid.isHeapAllocated());

        Variant vBool(true);
        Variant vI8(static_cast<i8>(-42));
        Variant vI16(static_cast<i16>(-1234));
        Variant vI32(static_cast<i32>(-100000));
        Variant vI64(static_cast<i64>(-900000000000ll));
        Variant vU8(static_cast<u8>(200));
        Variant vU16(static_cast<u16>(60000));
        Variant vU32(static_cast<u32>(4000000000u));
        Variant vU64(static_cast<u64>(123456789012345ull));
        Variant vF32(3.5f);
        Variant vF64(9.125);
        Variant vName(sampleName);
        Variant vUuid(sampleUuid);
        Variant vEntity(sampleEntity);
        Variant vVec2(Vec2f{1.0f, 2.0f});
        Variant vVec3(Vec3f{1.0f, 2.0f, 3.0f});
        Variant vVec4(Vec4f{1.0f, 2.0f, 3.0f, 4.0f});
        Variant vQuat(Quatf{0.0f, 0.0f, 0.0f, 1.0f});
        Variant vDVec(sampleDVec);
        Variant vStrView("hello_view");
        Variant vShortOwned = Variant::fromOwnedString("short_owned_str_23chars");
        Variant vEnum = Variant::fromEnum(SampleDamageKind::Fire);
        Variant vPtr = Variant::fromPtr(&targetObj);
        Variant vConstPtr = Variant::fromConstPtr(&targetObj);
        Variant vPod = Variant::fromValue(samplePod);

        // Copy & move all of them — still 0 allocations!
        Variant vDVecCopy = vDVec;
        Variant vShortCopy = vShortOwned;
        Variant vPodCopy = vPod;

        CYSIGYR_CHECK(!vBool.isHeapAllocated());
        CYSIGYR_CHECK(!vName.isHeapAllocated());
        CYSIGYR_CHECK(!vUuid.isHeapAllocated());
        CYSIGYR_CHECK(!vEntity.isHeapAllocated());
        CYSIGYR_CHECK(!vDVec.isHeapAllocated());
        CYSIGYR_CHECK(!vShortOwned.isHeapAllocated());
        CYSIGYR_CHECK(!vEnum.isHeapAllocated());
        CYSIGYR_CHECK(!vPtr.isHeapAllocated());
        CYSIGYR_CHECK(!vPod.isHeapAllocated());

        CYSIGYR_CHECK(vBool.tryGet<bool>() == true);
        CYSIGYR_CHECK(vI8.tryGet<i8>() == static_cast<i8>(-42));
        CYSIGYR_CHECK(vI16.tryGet<i16>() == static_cast<i16>(-1234));
        CYSIGYR_CHECK(vI32.tryGet<i32>() == -100000);
        CYSIGYR_CHECK(vI64.tryGet<i64>() == -900000000000ll);
        CYSIGYR_CHECK(vU8.tryGet<u8>() == 200u);
        CYSIGYR_CHECK(vU16.tryGet<u16>() == 60000u);
        CYSIGYR_CHECK(vU32.tryGet<u32>() == 4000000000u);
        CYSIGYR_CHECK(vU64.tryGet<u64>() == 123456789012345ull);
        CYSIGYR_CHECK(vF32.tryGet<f32>() == 3.5f);
        CYSIGYR_CHECK(vF64.tryGet<f64>() == 9.125);
        CYSIGYR_CHECK(vName.tryGet<cysokl::Name>() == sampleName);
        CYSIGYR_CHECK(vUuid.tryGet<cysokl::Uuid>() == sampleUuid);
        CYSIGYR_CHECK(vEntity.tryGet<EntityHandle>() == sampleEntity);
        CYSIGYR_CHECK(vVec2.tryGet<Vec2f>() == (Vec2f{1.0f, 2.0f}));
        CYSIGYR_CHECK(vVec3.tryGet<Vec3f>() == (Vec3f{1.0f, 2.0f, 3.0f}));
        CYSIGYR_CHECK(vVec4.tryGet<Vec4f>() == (Vec4f{1.0f, 2.0f, 3.0f, 4.0f}));
        CYSIGYR_CHECK(vQuat.tryGet<Quatf>() == (Quatf{0.0f, 0.0f, 0.0f, 1.0f}));
        CYSIGYR_CHECK(vDVecCopy.tryGet<DVec3>() == sampleDVec);
        CYSIGYR_CHECK(vStrView.asStringView() == std::string_view("hello_view"));
        CYSIGYR_CHECK(vShortCopy.asStringView() == std::string_view("short_owned_str_23chars"));
        CYSIGYR_CHECK(vEnum.tryGet<SampleDamageKind>() == SampleDamageKind::Fire);
        CYSIGYR_CHECK(vPtr.tryGet<SmallCustomPod*>() == &targetObj);
        CYSIGYR_CHECK(vConstPtr.tryGet<const SmallCustomPod*>() == &targetObj);
        CYSIGYR_CHECK(vPodCopy.tryGet<SmallCustomPod>() == samplePod);
        CYSIGYR_CHECK(vPodCopy.typeId() == TypeId::of<SmallCustomPod>());
        CYSIGYR_CHECK(vDVec.typeId() == TypeId::of<DVec3>());
        CYSIGYR_CHECK(vEnum.typeId() == TypeId::of<SampleDamageKind>());

        // Coercions
        CYSIGYR_CHECK(vI32.asF64() == -100000.0);
        CYSIGYR_CHECK(vF32.extract<f64>().value() == 3.5);
        CYSIGYR_CHECK(vI32.extract<f32>().value() == -100000.0f);
        CYSIGYR_CHECK(vStrView.extract<f32>().failed());
    }
    const usize allocAfter = gAllocCount.load(std::memory_order_relaxed);
    CYSIGYR_CHECK(allocAfter == allocBefore);
}

CYSIGYR_TEST(VariantHeapFallbackAndCleanup) {
    const usize allocBefore = gAllocCount.load(std::memory_order_relaxed);
    const usize freeBefore = gFreeCount.load(std::memory_order_relaxed);
    {
        const std::string longText = "this_owned_string_exceeds_23_bytes_and_uses_heap_allocation";
        Variant vStr = Variant::fromOwnedString(longText);
        CYSIGYR_CHECK(vStr.isHeapAllocated());
        CYSIGYR_CHECK(vStr.asStringView() == std::string_view(longText));

        Variant vStrCopy = vStr;
        CYSIGYR_CHECK(vStrCopy == vStr);
        Variant vStrMoved = std::move(vStrCopy);
        CYSIGYR_CHECK(vStrCopy.isVoid());
        CYSIGYR_CHECK(vStrMoved == vStr);

        LargeCustomObj big{};
        big.tag = 77;
        for (int i = 0; i < 8; ++i) {
            big.data[i] = static_cast<u64>(i * 10 + 1);
        }
        Variant vObj = Variant::fromValue(big);
        CYSIGYR_CHECK(vObj.isHeapAllocated());
        CYSIGYR_CHECK(vObj.typeId() == TypeId::of<LargeCustomObj>());
        auto got = vObj.tryGet<LargeCustomObj>();
        CYSIGYR_REQUIRE(got.has_value());
        CYSIGYR_CHECK(*got == big);

        Variant vObjCopy = vObj;
        CYSIGYR_CHECK(vObjCopy == vObj);
        CYSIGYR_CHECK(vObjCopy.asAnyView().tryAs<LargeCustomObj>()->tag == 77);
    }
    const usize allocs = gAllocCount.load(std::memory_order_relaxed) - allocBefore;
    const usize frees = gFreeCount.load(std::memory_order_relaxed) - freeBefore;
    CYSIGYR_CHECK(allocs > 0);
    CYSIGYR_CHECK(allocs == frees);
}

CYSIGYR_TEST(AnyViewAndAnyMutView) {
    SmallCustomPod pod{10u, 20u, 30.5};
    AnyMutView mutView = AnyMutView::from(pod);
    CYSIGYR_CHECK(mutView.isValid());
    CYSIGYR_CHECK(mutView.is<SmallCustomPod>());
    CYSIGYR_CHECK(!mutView.is<DVec3>());
    CYSIGYR_CHECK(mutView.tryAs<DVec3>() == nullptr);

    SmallCustomPod* ptr = mutView.tryAs<SmallCustomPod>();
    CYSIGYR_REQUIRE(ptr != nullptr);
    ptr->a = 42u;
    CYSIGYR_CHECK(pod.a == 42u);

    AnyView constView = mutView;
    CYSIGYR_CHECK(constView.isValid());
    CYSIGYR_CHECK(constView.tryAs<SmallCustomPod>()->a == 42u);
}

CYSIGYR_TEST(FlagsAndAttributes) {
    constexpr FieldFlags ff = FieldFlags::EditAnywhere | FieldFlags::ScriptReadWrite | FieldFlags::Replicated;
    CYSIGYR_CHECK(cysokl::hasAll(ff, FieldFlags::EditAnywhere | FieldFlags::Replicated));
    CYSIGYR_CHECK(!cysokl::hasAny(ff, FieldFlags::Transient));

    constexpr MethodFlags mf = MethodFlags::ScriptCallable | MethodFlags::ServerRpc;
    CYSIGYR_CHECK(cysokl::hasAny(mf, MethodFlags::ServerRpc));

    const EditorMeta em = makeEditorMeta("Health", "Current HP", 0.0, 100.0, 1.0);
    CYSIGYR_CHECK(std::string_view(em.category) == "Health");
    CYSIGYR_CHECK(std::string_view(em.tooltip) == "Current HP");
    CYSIGYR_CHECK(em.hasRange);
    CYSIGYR_CHECK(em.minValue == 0.0 && em.maxValue == 100.0 && em.step == 1.0);

    AttributeSet attrs;
    attrs.set("Units", "meters");
    attrs.set("ClampMin", "0");
    attrs.set("Units", "cm");
    CYSIGYR_CHECK(attrs.size() == 2);
    CYSIGYR_CHECK(attrs.get("Units") == "cm");
    CYSIGYR_CHECK(attrs.get("Missing", "default") == "default");
}

int main() {
    cysokl::AllocatorHooks hooks{};
    hooks.allocate = &trackingAlloc;
    hooks.deallocate = &trackingFree;
    hooks.user = nullptr;
    const bool hooksInstalled = cysokl::setAllocatorHooks(&hooks);
    if (!hooksInstalled) {
        std::fprintf(stderr, "warning: CySokl allocator hooks could not be installed before first alloc\n");
    }
    return cysigyr::test::runAll("CySigyr.Contracts");
}
