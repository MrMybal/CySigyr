// CySigyr - Variant.h
// 32-byte Small Buffer Optimization (SBO) zero-allocation Variant.
//
// Zero heap allocation for: void, bool, i8..i64, u8..u64, f32, f64, cysokl::Name, cysokl::Uuid,
// EntityHandle, Vec2f, Vec3f, Vec4f, Quatf, DVec3 (24B!), std::string_view, short owned strings
// (<= 23 bytes), Enum (TypeId + i64), TypedPtr/ConstTypedPtr (TypeId + ptr), and any custom
// trivially copyable POD <= 16 bytes (alignof <= 8), and ScriptCallable (reference-counted handle: copying it
// is an atomic increment, never an allocation).
//
// Larger or non-trivial user types transparently fall back to a CySokl-allocated HeapBox.
//
// Hot-Reload invariant: a HeapObject Variant stores function pointers (clone/destroy/equals) instantiated
// in the module that created it. Such Variants must be destroyed BEFORE that module (DLL/.so) is unloaded.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/AnyView.h"
#include "cysigyr/core/ScriptCallable.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Version.h"
#include "cysokl/memory/AlignedAlloc.h"
#include "cysokl/types/Status.h"

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cysigyr {

enum class VariantKind : u8 {
    Void = 0,
    Bool,
    I8,
    I16,
    I32,
    I64,
    U8,
    U16,
    U32,
    U64,
    F32,
    F64,
    Name,
    Uuid,
    EntityHandle,
    Vec2f,
    Vec3f,
    Vec4f,
    Quatf,
    DVec3,
    StringView,
    OwnedString,
    Enum,
    TypedPtr,
    ConstTypedPtr,
    InlinePod,
    HeapObject,
    /// ScriptCallable handle (0.2). Appended: the values of the kinds above are unchanged.
    Callable,
};

struct TypedPtrValue {
    void* ptr = nullptr;
    TypeId typeId{};
    friend constexpr bool operator==(const TypedPtrValue&, const TypedPtrValue&) noexcept = default;
};

struct ConstTypedPtrValue {
    const void* ptr = nullptr;
    TypeId typeId{};
    friend constexpr bool operator==(const ConstTypedPtrValue&, const ConstTypedPtrValue&) noexcept = default;
};

struct EnumValue {
    i64 value = 0;
    TypeId typeId{};
    friend constexpr bool operator==(const EnumValue&, const EnumValue&) noexcept = default;
};

namespace detail {

struct VariantHeapOps {
    void* (*clone)(const void* box) noexcept;
    void (*destroy)(void* box) noexcept;
    bool (*equals)(const void* aBox, const void* bBox) noexcept;
    const void* (*payload)(const void* box) noexcept;
    void* (*payloadMut)(void* box) noexcept;
    TypeId (*typeId)(const void* box) noexcept;
};

struct VariantHeapBoxHeader {
    const VariantHeapOps* ops = nullptr;
    TypeId typeId{};
};

template <typename T>
struct VariantHeapBox {
    VariantHeapBoxHeader header;
    alignas(T) unsigned char payload[sizeof(T)];

    T* objectPtr() noexcept { return std::launder(reinterpret_cast<T*>(payload)); }
    const T* objectPtr() const noexcept { return std::launder(reinterpret_cast<const T*>(payload)); }
};

template <typename T>
concept VariantHeapEquatable = requires(const T& x, const T& y) {
    { x == y } -> std::convertible_to<bool>;
};

template <typename T>
struct VariantHeapBoxOps {
    // Plain static functions rather than lambdas: Android NDK r27's clang 18 crashes instantiating the lambda
    // version (requires-expression inside a lambda of a function template).
    static constexpr usize kAlign =
        alignof(VariantHeapBox<T>) > alignof(std::max_align_t) ? alignof(VariantHeapBox<T>) : alignof(std::max_align_t);

    static void* clone(const void* rawBox) noexcept {
        const auto* src = static_cast<const VariantHeapBox<T>*>(rawBox);
        void* mem = cysokl::alignedAlloc(sizeof(VariantHeapBox<T>), kAlign);
        if (mem == nullptr) {
            return nullptr;
        }
        auto* dst = new (mem) VariantHeapBox<T>{src->header, {}};
        std::construct_at(reinterpret_cast<T*>(dst->payload), *src->objectPtr());
        return dst;
    }

    static void destroy(void* rawBox) noexcept {
        auto* box = static_cast<VariantHeapBox<T>*>(rawBox);
        std::destroy_at(box->objectPtr());
        box->~VariantHeapBox<T>();
        cysokl::alignedFree(box);
    }

    static bool equals(const void* rawA, const void* rawB) noexcept {
        const auto* a = static_cast<const VariantHeapBox<T>*>(rawA);
        const auto* b = static_cast<const VariantHeapBox<T>*>(rawB);
        if constexpr (VariantHeapEquatable<T>) {
            return static_cast<bool>(*a->objectPtr() == *b->objectPtr());
        } else {
            return a == b;
        }
    }

    static const void* payload(const void* rawBox) noexcept {
        return static_cast<const VariantHeapBox<T>*>(rawBox)->objectPtr();
    }

    static void* payloadMut(void* rawBox) noexcept { return static_cast<VariantHeapBox<T>*>(rawBox)->objectPtr(); }

    static TypeId typeId(const void* rawBox) noexcept {
        return static_cast<const VariantHeapBox<T>*>(rawBox)->header.typeId;
    }

    static constexpr VariantHeapOps kOps{&clone, &destroy, &equals, &payload, &payloadMut, &typeId};
};

template <typename T>
const VariantHeapOps* heapOpsFor() noexcept {
    return &VariantHeapBoxOps<T>::kOps;
}

template <typename T, typename U = const T&>
void* allocateHeapBox(U&& value, TypeId id) noexcept {
    void* mem = cysokl::alignedAlloc(sizeof(VariantHeapBox<T>), VariantHeapBoxOps<T>::kAlign);
    if (mem == nullptr) {
        return nullptr;
    }
    auto* box = new (mem) VariantHeapBox<T>{VariantHeapBoxHeader{heapOpsFor<T>(), id}, {}};
    std::construct_at(reinterpret_cast<T*>(box->payload), std::forward<U>(value));
    return box;
}

/// Built-in Variant kinds that fromValue stores without a HeapObject box.
template <typename T>
inline constexpr bool kIsVariantScalar =
    std::is_same_v<T, bool> || std::is_same_v<T, i8> || std::is_same_v<T, i16> || std::is_same_v<T, i32> ||
    std::is_same_v<T, i64> || std::is_same_v<T, u8> || std::is_same_v<T, u16> || std::is_same_v<T, u32> ||
    std::is_same_v<T, u64> || std::is_same_v<T, f32> || std::is_same_v<T, f64> || std::is_same_v<T, cysokl::Name> ||
    std::is_same_v<T, cysokl::Uuid> || std::is_same_v<T, EntityHandle> || std::is_same_v<T, Vec2f> ||
    std::is_same_v<T, Vec3f> || std::is_same_v<T, Vec4f> || std::is_same_v<T, Quatf> || std::is_same_v<T, DVec3> ||
    std::is_same_v<T, std::string_view>;

struct HeapStringBox {
    usize length = 0;
    // Followed immediately by (length + 1) chars (NUL-terminated).
    char* chars() noexcept { return reinterpret_cast<char*>(this + 1); }
    const char* chars() const noexcept { return reinterpret_cast<const char*>(this + 1); }
};

CYSIGYR_API HeapStringBox* allocHeapString(std::string_view text) noexcept;
CYSIGYR_API void freeHeapString(HeapStringBox* box) noexcept;

} // namespace detail

class Variant;

namespace detail {
/// True when Variant::fromValue(T) allocates a HeapObject box (non-trivial or large user types).
template <typename T>
inline constexpr bool kVariantBoxesOnHeap =
    !std::is_same_v<T, Variant> && !kIsVariantScalar<T> && !std::is_same_v<T, std::string> &&
    !std::is_same_v<T, cysokl::String> && !std::is_same_v<T, const char*> && !kIsNonFixedInteger<T> &&
    !std::is_enum_v<T> && !std::is_pointer_v<T> && !std::is_same_v<T, ScriptCallable> && !IsScriptFunction<T>::value &&
    !(std::is_trivially_copyable_v<T> && sizeof(T) <= 16 && alignof(T) <= 8);

/// The value of the enum E whose 64 bits (EnumValue::value) are `bits`; nothing when E has fewer and they do not fit.
template <typename E>
[[nodiscard]] constexpr std::optional<E> enumFromBits(i64 bits) noexcept {
    const auto held = static_cast<std::underlying_type_t<E>>(bits);
    return static_cast<i64>(held) == bits ? std::optional<E>(static_cast<E>(held)) : std::nullopt;
}

/// The value of the enum E whose number is `number`; nothing when it is out of the range of E's underlying type.
template <typename E, typename Int>
[[nodiscard]] constexpr std::optional<E> enumFromNumber(Int number) noexcept {
    using Underlying = std::underlying_type_t<E>;
    if constexpr (std::is_signed_v<Int> && !std::is_signed_v<Underlying>) {
        if (number < 0) {
            return std::nullopt;
        }
    } else if constexpr (!std::is_signed_v<Int> && std::is_signed_v<Underlying>) {
        if (number > static_cast<Int>(std::numeric_limits<Underlying>::max())) {
            return std::nullopt;
        }
    }
    const auto held = static_cast<Underlying>(number);
    return static_cast<Int>(held) == number ? std::optional<E>(static_cast<E>(held)) : std::nullopt;
}
} // namespace detail

/// 32-byte SBO zero-allocation dynamic value container.
class Variant {
public:
    static constexpr usize kSboCapacity = 24;
    static constexpr usize kSmallStringMax = 23;
    static constexpr usize kInlinePodMax = 16;

    // --- Default / Void ------------------------------------------------------------------------
    constexpr Variant() noexcept = default;

    // --- Copy / Move / Destroy -----------------------------------------------------------------
    Variant(const Variant& other) noexcept { copyFrom(other); }

    Variant(Variant&& other) noexcept {
        std::memcpy(storage_, other.storage_, sizeof(storage_));
        kind_ = other.kind_;
        flags_ = other.flags_;
        size_ = other.size_;
        aux_ = other.aux_;
        other.kind_ = VariantKind::Void;
        other.flags_ = 0;
        other.size_ = 0;
        other.aux_ = 0;
    }

    Variant& operator=(const Variant& other) noexcept {
        if (this != &other) {
            destroyHeapIfNeeded();
            copyFrom(other);
        }
        return *this;
    }

    Variant& operator=(Variant&& other) noexcept {
        if (this != &other) {
            destroyHeapIfNeeded();
            std::memcpy(storage_, other.storage_, sizeof(storage_));
            kind_ = other.kind_;
            flags_ = other.flags_;
            size_ = other.size_;
            aux_ = other.aux_;
            other.kind_ = VariantKind::Void;
            other.flags_ = 0;
            other.size_ = 0;
            other.aux_ = 0;
        }
        return *this;
    }

    ~Variant() noexcept { destroyHeapIfNeeded(); }

    // --- Built-in SBO constructors (0 heap allocations) ----------------------------------------
    Variant(bool v) noexcept { storePod(VariantKind::Bool, v); }
    Variant(i8 v) noexcept { storePod(VariantKind::I8, v); }
    Variant(i16 v) noexcept { storePod(VariantKind::I16, v); }
    Variant(i32 v) noexcept { storePod(VariantKind::I32, v); }
    Variant(i64 v) noexcept { storePod(VariantKind::I64, v); }
    Variant(u8 v) noexcept { storePod(VariantKind::U8, v); }
    Variant(u16 v) noexcept { storePod(VariantKind::U16, v); }
    Variant(u32 v) noexcept { storePod(VariantKind::U32, v); }
    Variant(u64 v) noexcept { storePod(VariantKind::U64, v); }
    Variant(f32 v) noexcept { storePod(VariantKind::F32, v); }
    Variant(f64 v) noexcept { storePod(VariantKind::F64, v); }
    Variant(cysokl::Name v) noexcept { storePod(VariantKind::Name, v); }
    Variant(cysokl::Uuid v) noexcept { storePod(VariantKind::Uuid, v); }
    Variant(EntityHandle v) noexcept { storePod(VariantKind::EntityHandle, v); }
    Variant(Vec2f v) noexcept { storePod(VariantKind::Vec2f, v); }
    Variant(Vec3f v) noexcept { storePod(VariantKind::Vec3f, v); }
    Variant(Vec4f v) noexcept { storePod(VariantKind::Vec4f, v); }
    Variant(Quatf v) noexcept { storePod(VariantKind::Quatf, v); }
    Variant(DVec3 v) noexcept { storePod(VariantKind::DVec3, v); }
    Variant(std::string_view v) noexcept { storePod(VariantKind::StringView, v); }
    /// Non-owning: the Variant stores a std::string_view onto `s` (use fromOwnedString to copy).
    Variant(const char* s) noexcept : Variant(s != nullptr ? std::string_view(s) : std::string_view{}) {}
    Variant(char* s) noexcept : Variant(static_cast<const char*>(s)) {}
    Variant(const std::string& s) noexcept { initOwnedString(std::string_view(s)); }
    /// A null callable makes a Void Variant.
    Variant(const ScriptCallable& c) noexcept { initCallable(ScriptCallable(c)); }
    Variant(ScriptCallable&& c) noexcept { initCallable(std::move(c)); }

    /// `long` / `long long` (whichever is not a fixed-width alias here) map to the same-size fixed-width kind.
    template <typename T>
        requires detail::kIsNonFixedInteger<T>
    Variant(T v) noexcept : Variant(static_cast<detail::FixedIntegerOf<T>>(v)) {}

    /// Raw pointers must be wrapped explicitly with fromPtr()/fromConstPtr(): without these deleted overloads
    /// any `T*` (or member pointer) would silently convert to `Variant(bool)`.
    template <typename T>
    Variant(T*) = delete;
    template <typename C, typename M>
    Variant(M C::*) = delete;

    // --- Explicit factory methods --------------------------------------------------------------
    [[nodiscard]] static Variant makeVoid() noexcept { return Variant(); }

    [[nodiscard]] static Variant fromOwnedString(std::string_view text) noexcept {
        Variant v;
        v.initOwnedString(text);
        return v;
    }

    [[nodiscard]] static Variant fromEnum(TypeId enumTypeId, i64 rawValue) noexcept {
        Variant v;
        v.storePod(VariantKind::Enum, EnumValue{rawValue, enumTypeId});
        return v;
    }

    template <typename E>
        requires(std::is_enum_v<E> && HasCanonicalTypeName<E>)
    [[nodiscard]] static Variant fromEnum(E value) noexcept {
        return fromEnum(TypeId::of<E>(), static_cast<i64>(value));
    }

    [[nodiscard]] static Variant fromPtr(void* ptr, TypeId targetType) noexcept {
        Variant v;
        v.storePod(VariantKind::TypedPtr, TypedPtrValue{ptr, targetType});
        return v;
    }

    template <typename T>
        requires HasCanonicalTypeName<T>
    [[nodiscard]] static Variant fromPtr(T* ptr) noexcept {
        return fromPtr(static_cast<void*>(ptr), TypeId::of<T>());
    }

    [[nodiscard]] static Variant fromConstPtr(const void* ptr, TypeId targetType) noexcept {
        Variant v;
        v.storePod(VariantKind::ConstTypedPtr, ConstTypedPtrValue{ptr, targetType});
        return v;
    }

    template <typename T>
        requires HasCanonicalTypeName<T>
    [[nodiscard]] static Variant fromConstPtr(const T* ptr) noexcept {
        return fromConstPtr(static_cast<const void*>(ptr), TypeId::of<T>());
    }

    [[nodiscard]] static Variant fromAnyView(AnyView view) noexcept {
        return fromConstPtr(view.rawPtr(), view.typeId());
    }

    [[nodiscard]] static Variant fromAnyMutView(AnyMutView view) noexcept {
        return fromPtr(view.rawPtr(), view.typeId());
    }

    /// Generic constructor for any supported C++ type (primitives, enums, strings, PODs, objects).
    template <typename T>
    [[nodiscard]] static Variant fromValue(const T& value) noexcept {
        using Bare = std::remove_cvref_t<T>;
        if constexpr (std::is_same_v<Bare, Variant>) {
            return value;
        } else if constexpr (detail::kIsVariantScalar<Bare>) {
            return Variant(value);
        } else if constexpr (std::is_same_v<Bare, ScriptCallable>) {
            return Variant(value);
        } else if constexpr (detail::IsScriptFunction<Bare>::value) {
            return Variant(value.callable());
        } else if constexpr (std::is_same_v<Bare, std::string>) {
            return fromOwnedString(value);
        } else if constexpr (std::is_same_v<Bare, cysokl::String>) {
            return fromOwnedString(value.view()); // text, like std::string
        } else if constexpr (std::is_same_v<Bare, const char*>) {
            return Variant(value);
        } else if constexpr (detail::kIsNonFixedInteger<Bare>) {
            return Variant(static_cast<detail::FixedIntegerOf<Bare>>(value));
        } else if constexpr (std::is_enum_v<Bare>) {
            if constexpr (HasCanonicalTypeName<Bare>) {
                return fromEnum(TypeId::of<Bare>(), static_cast<i64>(value));
            } else {
                return Variant(static_cast<i64>(value));
            }
        } else if constexpr (std::is_pointer_v<Bare>) {
            using Pointee = std::remove_pointer_t<Bare>;
            if constexpr (std::is_void_v<Pointee>) {
                if constexpr (std::is_const_v<Pointee>) {
                    return fromConstPtr(value, TypeId::of<void>());
                } else {
                    return fromPtr(value, TypeId::of<void>());
                }
            } else if constexpr (std::is_const_v<Pointee>) {
                return fromConstPtr(value, TypeId::of<std::remove_cv_t<Pointee>>());
            } else {
                return fromPtr(value, TypeId::of<Pointee>());
            }
        } else if constexpr (std::is_trivially_copyable_v<Bare> && sizeof(Bare) <= kInlinePodMax &&
                             alignof(Bare) <= 8) {
            return fromInlinePod(value, TypeId::of<Bare>());
        } else {
            return fromHeapObject(value, TypeId::of<Bare>());
        }
    }

    /// Note: InlinePod equality is bytewise (memcmp), so types with padding bytes or floating-point members
    /// (-0.0 / NaN) may compare unequal although `T::operator==` would say otherwise.
    template <typename T>
        requires(std::is_trivially_copyable_v<T> && sizeof(T) <= kInlinePodMax && alignof(T) <= 8)
    [[nodiscard]] static Variant fromInlinePod(const T& value, TypeId id) noexcept {
        Variant v;
        v.kind_ = VariantKind::InlinePod;
        v.size_ = static_cast<u16>(sizeof(T));
        std::memset(v.storage_, 0, sizeof(v.storage_));
        std::memcpy(v.storage_, &value, sizeof(T));
        std::memcpy(v.storage_ + 16, &id, sizeof(TypeId));
        return v;
    }

    template <typename T>
    [[nodiscard]] static Variant fromHeapObject(const T& value, TypeId id) noexcept {
        Variant v;
        void* box = detail::allocateHeapBox<T>(value, id);
        if (box != nullptr) {
            v.kind_ = VariantKind::HeapObject;
            v.flags_ = kFlagHeapAllocated;
            std::memcpy(v.storage_, &box, sizeof(void*));
        }
        return v;
    }

    /// Like fromHeapObject, moving `value` into the box instead of copying it.
    template <typename T>
        requires(!std::is_lvalue_reference_v<T> && std::is_nothrow_move_constructible_v<T>)
    [[nodiscard]] static Variant fromHeapObjectMoved(T&& value, TypeId id) noexcept {
        Variant v;
        void* box = detail::allocateHeapBox<T>(std::move(value), id);
        if (box != nullptr) {
            v.kind_ = VariantKind::HeapObject;
            v.flags_ = kFlagHeapAllocated;
            std::memcpy(v.storage_, &box, sizeof(void*));
        }
        return v;
    }

    // --- State & Type inspection ---------------------------------------------------------------
    [[nodiscard]] constexpr VariantKind kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr bool isVoid() const noexcept { return kind_ == VariantKind::Void; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return kind_ != VariantKind::Void; }
    [[nodiscard]] constexpr bool isHeapAllocated() const noexcept { return (flags_ & kFlagHeapAllocated) != 0; }

    [[nodiscard]] CYSIGYR_API TypeId typeId() const noexcept;

    void reset() noexcept {
        destroyHeapIfNeeded();
        kind_ = VariantKind::Void;
        flags_ = 0;
        size_ = 0;
        aux_ = 0;
    }

    // --- Exact typed getters -------------------------------------------------------------------
    template <typename T>
    [[nodiscard]] std::optional<T> tryGet() const noexcept {
        using Bare = std::remove_cvref_t<T>;
        if constexpr (std::is_same_v<Bare, bool>) {
            return kind_ == VariantKind::Bool ? std::optional<bool>(loadPod<bool>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, i8>) {
            return kind_ == VariantKind::I8 ? std::optional<i8>(loadPod<i8>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, i16>) {
            return kind_ == VariantKind::I16 ? std::optional<i16>(loadPod<i16>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, i32>) {
            return kind_ == VariantKind::I32 ? std::optional<i32>(loadPod<i32>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, i64>) {
            return kind_ == VariantKind::I64 ? std::optional<i64>(loadPod<i64>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, u8>) {
            return kind_ == VariantKind::U8 ? std::optional<u8>(loadPod<u8>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, u16>) {
            return kind_ == VariantKind::U16 ? std::optional<u16>(loadPod<u16>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, u32>) {
            return kind_ == VariantKind::U32 ? std::optional<u32>(loadPod<u32>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, u64>) {
            return kind_ == VariantKind::U64 ? std::optional<u64>(loadPod<u64>()) : std::nullopt;
        } else if constexpr (detail::kIsNonFixedInteger<Bare>) {
            if (auto v = tryGet<detail::FixedIntegerOf<Bare>>()) {
                return static_cast<Bare>(*v);
            }
            return std::nullopt;
        } else if constexpr (std::is_same_v<Bare, f32>) {
            return kind_ == VariantKind::F32 ? std::optional<f32>(loadPod<f32>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, f64>) {
            return kind_ == VariantKind::F64 ? std::optional<f64>(loadPod<f64>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, cysokl::Name>) {
            return kind_ == VariantKind::Name ? std::optional<cysokl::Name>(loadPod<cysokl::Name>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, cysokl::Uuid>) {
            return kind_ == VariantKind::Uuid ? std::optional<cysokl::Uuid>(loadPod<cysokl::Uuid>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, EntityHandle>) {
            return kind_ == VariantKind::EntityHandle ? std::optional<EntityHandle>(loadPod<EntityHandle>())
                                                      : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, Vec2f>) {
            return kind_ == VariantKind::Vec2f ? std::optional<Vec2f>(loadPod<Vec2f>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, Vec3f>) {
            return kind_ == VariantKind::Vec3f ? std::optional<Vec3f>(loadPod<Vec3f>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, Vec4f>) {
            return kind_ == VariantKind::Vec4f ? std::optional<Vec4f>(loadPod<Vec4f>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, Quatf>) {
            return kind_ == VariantKind::Quatf ? std::optional<Quatf>(loadPod<Quatf>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, DVec3>) {
            return kind_ == VariantKind::DVec3 ? std::optional<DVec3>(loadPod<DVec3>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, std::string_view>) {
            return asStringView();
        } else if constexpr (std::is_same_v<Bare, std::string>) {
            if (auto sv = asStringView()) {
                return std::string(*sv);
            }
            return std::nullopt;
        } else if constexpr (std::is_same_v<Bare, cysokl::String>) {
            if (auto sv = asStringView()) {
                return cysokl::String(*sv);
            }
            return std::nullopt;
        } else if constexpr (std::is_same_v<Bare, TypedPtrValue>) {
            return kind_ == VariantKind::TypedPtr ? std::optional<TypedPtrValue>(loadPod<TypedPtrValue>())
                                                  : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, ConstTypedPtrValue>) {
            if (kind_ == VariantKind::ConstTypedPtr) {
                return loadPod<ConstTypedPtrValue>();
            }
            if (kind_ == VariantKind::TypedPtr) {
                const auto p = loadPod<TypedPtrValue>();
                return ConstTypedPtrValue{p.ptr, p.typeId};
            }
            return std::nullopt;
        } else if constexpr (std::is_same_v<Bare, EnumValue>) {
            return kind_ == VariantKind::Enum ? std::optional<EnumValue>(loadPod<EnumValue>()) : std::nullopt;
        } else if constexpr (std::is_same_v<Bare, ScriptCallable>) {
            return kind_ == VariantKind::Callable ? std::optional<ScriptCallable>(*callablePtr()) : std::nullopt;
        } else if constexpr (std::is_enum_v<Bare>) {
            if (kind_ == VariantKind::Enum) {
                const auto e = loadPod<EnumValue>();
                if constexpr (HasCanonicalTypeName<Bare>) {
                    if (e.typeId != TypeId::of<Bare>()) {
                        return std::nullopt;
                    }
                }
                return detail::enumFromBits<Bare>(e.value);
            }
            return std::nullopt;
        } else if constexpr (std::is_pointer_v<Bare>) {
            using Pointee = std::remove_pointer_t<Bare>;
            if constexpr (std::is_const_v<Pointee>) {
                const TypeId expected = TypeId::of<std::remove_cv_t<Pointee>>();
                if (kind_ == VariantKind::ConstTypedPtr) {
                    const auto p = loadPod<ConstTypedPtrValue>();
                    if (p.typeId == expected || std::is_void_v<Pointee>) {
                        return static_cast<Bare>(p.ptr);
                    }
                } else if (kind_ == VariantKind::TypedPtr) {
                    const auto p = loadPod<TypedPtrValue>();
                    if (p.typeId == expected || std::is_void_v<Pointee>) {
                        return static_cast<Bare>(p.ptr);
                    }
                }
                return std::nullopt;
            } else {
                const TypeId expected = TypeId::of<Pointee>();
                if (kind_ == VariantKind::TypedPtr) {
                    const auto p = loadPod<TypedPtrValue>();
                    if (p.typeId == expected || std::is_void_v<Pointee>) {
                        return static_cast<Bare>(p.ptr);
                    }
                }
                return std::nullopt;
            }
        } else if constexpr (std::is_trivially_copyable_v<Bare> && sizeof(Bare) <= kInlinePodMax &&
                             alignof(Bare) <= 8) {
            if (kind_ == VariantKind::InlinePod && size_ == sizeof(Bare) && inlinePodTypeId() == TypeId::of<Bare>()) {
                Bare out{};
                std::memcpy(&out, storage_, sizeof(Bare));
                return out;
            }
            return std::nullopt;
        } else {
            if (kind_ == VariantKind::HeapObject) {
                const auto* box = loadHeapBoxHeader();
                if (box != nullptr && box->typeId == TypeId::of<Bare>()) {
                    // TypeId matched: the box is a VariantHeapBox<Bare>, read the payload directly (no indirect call).
                    return *static_cast<const detail::VariantHeapBox<Bare>*>(static_cast<const void*>(box))->objectPtr();
                }
            }
            return std::nullopt;
        }
    }

    // --- Coerced getters (useful for scripting runtimes & C ABI) -------------------------------
    [[nodiscard]] CYSIGYR_API std::optional<bool> asBool() const noexcept;
    /// From a floating-point number: its whole part, when it is in range.
    [[nodiscard]] CYSIGYR_API std::optional<i64> asI64() const noexcept;
    /// From a floating-point number: only a whole one, from zero up.
    [[nodiscard]] CYSIGYR_API std::optional<u64> asU64() const noexcept;
    [[nodiscard]] CYSIGYR_API std::optional<f64> asF64() const noexcept;
    [[nodiscard]] CYSIGYR_API std::optional<std::string_view> asStringView() const noexcept;

    /// Converts this Variant to `T`, allowing safe numeric widening/narrowing for script calls.
    template <typename T>
    [[nodiscard]] cysokl::Result<std::remove_cvref_t<T>> extract() const noexcept {
        using Bare = std::remove_cvref_t<T>;
        if constexpr (std::is_same_v<Bare, Variant>) {
            return *this;
        } else if constexpr (std::is_same_v<Bare, bool>) {
            if (auto v = asBool()) {
                return *v;
            }
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Variant is not convertible to bool");
        } else if constexpr (std::is_integral_v<Bare> && std::is_signed_v<Bare>) {
            if (auto exact = tryGet<Bare>()) {
                return *exact;
            }
            if (auto v = asI64()) {
                if (*v >= static_cast<i64>(std::numeric_limits<Bare>::min()) &&
                    *v <= static_cast<i64>(std::numeric_limits<Bare>::max())) {
                    return static_cast<Bare>(*v);
                }
                return cysokl::Status(cysokl::ErrorCode::OutOfRange, "Variant integer out of target signed range");
            }
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Variant is not convertible to signed integer");
        } else if constexpr (std::is_integral_v<Bare> && std::is_unsigned_v<Bare>) {
            if (auto exact = tryGet<Bare>()) {
                return *exact;
            }
            if (auto v = asU64()) {
                if (*v <= static_cast<u64>(std::numeric_limits<Bare>::max())) {
                    return static_cast<Bare>(*v);
                }
                return cysokl::Status(cysokl::ErrorCode::OutOfRange, "Variant integer out of target unsigned range");
            }
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Variant is not convertible to unsigned integer");
        } else if constexpr (std::is_floating_point_v<Bare>) {
            if (auto exact = tryGet<Bare>()) {
                return *exact;
            }
            if (auto v = asF64()) {
                if constexpr (std::is_same_v<Bare, f32>) {
                    // A finite number no f32 is near is refused, never turned into an infinity. The f64 that round
                    // to the largest f32 are kept: its shortest text ("3.4028235e38") reads as one of them.
                    constexpr f64 kLargest = static_cast<f64>(std::numeric_limits<f32>::max());
                    constexpr f64 kRoundsToInfinity = 340282356779733661637539395458142568448.0; // 2^128 - 2^103
                    if (std::isfinite(*v) && std::fabs(*v) > kLargest) {
                        if (std::fabs(*v) >= kRoundsToInfinity) {
                            return cysokl::Status(cysokl::ErrorCode::OutOfRange, "Variant number out of target f32 range");
                        }
                        return *v > 0.0 ? std::numeric_limits<f32>::max() : std::numeric_limits<f32>::lowest();
                    }
                }
                return static_cast<Bare>(*v);
            }
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Variant is not convertible to floating-point");
        } else if constexpr (std::is_enum_v<Bare>) {
            if (auto exact = tryGet<Bare>()) {
                return *exact;
            }
            // Like an integer of the enum's underlying type: refused out of its range, never truncated.
            std::optional<Bare> inRange;
            if (auto v = asI64()) {
                inRange = detail::enumFromNumber<Bare>(*v);
            } else if (auto w = asU64()) { // above the largest i64
                inRange = detail::enumFromNumber<Bare>(*w);
            } else {
                return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Variant is not convertible to enum");
            }
            if (inRange) {
                return *inRange;
            }
            return cysokl::Status(cysokl::ErrorCode::OutOfRange, "Variant integer out of target enum range");
        } else if constexpr (std::is_same_v<Bare, cysokl::Name>) {
            if (auto exact = tryGet<cysokl::Name>()) {
                return *exact;
            }
            if (auto sv = asStringView()) {
                return cysokl::Name(*sv);
            }
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Variant is not convertible to Name");
        } else if constexpr (std::is_same_v<Bare, ScriptCallable>) {
            // A Void Variant (a script passing nil for an optional callback) is an empty callable.
            if (kind_ == VariantKind::Callable) {
                return *callablePtr();
            }
            if (kind_ == VariantKind::Void) {
                return ScriptCallable{};
            }
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Variant is not a callable");
        } else if constexpr (detail::IsScriptFunction<Bare>::value) {
            auto callable = extract<ScriptCallable>();
            if (callable.failed()) {
                return callable.status();
            }
            return Bare(std::move(callable).value());
        } else {
            if (auto exact = tryGet<Bare>()) {
                return *exact;
            }
            if constexpr (HasCanonicalTypeName<Bare> && std::is_copy_constructible_v<Bare>) {
                // A pointer view (TypedPtr / ConstTypedPtr) of exactly this type: copy the target.
                if (kind_ == VariantKind::TypedPtr || kind_ == VariantKind::ConstTypedPtr) {
                    if (const Bare* target = tryView<Bare>()) {
                        return *target;
                    }
                }
            }
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Variant type mismatch");
        }
    }

    /// Zero-copy access to a T held by this Variant: the payload of a HeapObject box, the target of a
    /// TypedPtr / ConstTypedPtr, or the bytes of an InlinePod, when the TypeId is exactly T's. nullptr otherwise.
    /// Valid while this Variant (and, for pointers, the pointee) lives and is not modified.
    template <typename T>
        requires HasCanonicalTypeName<T>
    [[nodiscard]] const T* tryView() const noexcept {
        using Bare = std::remove_cvref_t<T>;
        constexpr TypeId kId = TypeId::of<Bare>();
        switch (kind_) {
        case VariantKind::HeapObject: {
            const auto* box = loadHeapBoxHeader();
            if (box != nullptr && box->typeId == kId) {
                return static_cast<const detail::VariantHeapBox<Bare>*>(static_cast<const void*>(box))->objectPtr();
            }
            return nullptr;
        }
        case VariantKind::TypedPtr: {
            const auto p = loadPod<TypedPtrValue>();
            return p.typeId == kId ? static_cast<const Bare*>(p.ptr) : nullptr;
        }
        case VariantKind::ConstTypedPtr: {
            const auto p = loadPod<ConstTypedPtrValue>();
            return p.typeId == kId ? static_cast<const Bare*>(p.ptr) : nullptr;
        }
        case VariantKind::InlinePod:
            if constexpr (std::is_trivially_copyable_v<Bare> && sizeof(Bare) <= kInlinePodMax && alignof(Bare) <= 8) {
                if (size_ == sizeof(Bare) && inlinePodTypeId() == kId) {
                    return std::launder(reinterpret_cast<const Bare*>(storage_));
                }
            }
            return nullptr;
        default: return nullptr;
        }
    }

    // --- Non-owning view access ----------------------------------------------------------------
    [[nodiscard]] CYSIGYR_API AnyView asAnyView() const noexcept;
    [[nodiscard]] CYSIGYR_API AnyMutView asAnyMutView() noexcept;

    friend CYSIGYR_API bool operator==(const Variant& a, const Variant& b) noexcept;

private:
    static constexpr u8 kFlagHeapAllocated = 1u << 0;

    template <typename T>
    void storePod(VariantKind k, const T& value) noexcept {
        static_assert(sizeof(T) <= kSboCapacity && alignof(T) <= 8 && std::is_trivially_copyable_v<T>);
        kind_ = k;
        flags_ = 0;
        size_ = static_cast<u16>(sizeof(T));
        aux_ = 0;
        std::memcpy(storage_, &value, sizeof(T));
    }

    template <typename T>
    [[nodiscard]] T loadPod() const noexcept {
        static_assert(sizeof(T) <= kSboCapacity && std::is_trivially_copyable_v<T>);
        T value{};
        std::memcpy(&value, storage_, sizeof(T));
        return value;
    }

    [[nodiscard]] TypeId inlinePodTypeId() const noexcept {
        TypeId id{};
        std::memcpy(&id, storage_ + 16, sizeof(TypeId));
        return id;
    }

    [[nodiscard]] const detail::VariantHeapBoxHeader* loadHeapBoxHeader() const noexcept {
        void* ptr = nullptr;
        std::memcpy(&ptr, storage_, sizeof(void*));
        return static_cast<const detail::VariantHeapBoxHeader*>(ptr);
    }

    [[nodiscard]] detail::VariantHeapBoxHeader* loadHeapBoxHeaderMut() noexcept {
        void* ptr = nullptr;
        std::memcpy(&ptr, storage_, sizeof(void*));
        return static_cast<detail::VariantHeapBoxHeader*>(ptr);
    }

    [[nodiscard]] const ScriptCallable* callablePtr() const noexcept {
        return std::launder(reinterpret_cast<const ScriptCallable*>(storage_));
    }

    void initCallable(ScriptCallable&& c) noexcept {
        if (c.isNull()) {
            return; // Void
        }
        // Heap flag: copies and destruction take the out-of-line slow path (retain / release), so the inline
        // fast path of every other kind is unchanged.
        kind_ = VariantKind::Callable;
        flags_ = kFlagHeapAllocated;
        size_ = static_cast<u16>(sizeof(ScriptCallable));
        aux_ = 0;
        ::new (static_cast<void*>(storage_)) ScriptCallable(std::move(c));
    }

    [[nodiscard]] const detail::HeapStringBox* loadHeapStringBox() const noexcept {
        void* ptr = nullptr;
        std::memcpy(&ptr, storage_, sizeof(void*));
        return static_cast<const detail::HeapStringBox*>(ptr);
    }

    [[nodiscard]] detail::HeapStringBox* loadHeapStringBoxMut() noexcept {
        void* ptr = nullptr;
        std::memcpy(&ptr, storage_, sizeof(void*));
        return static_cast<detail::HeapStringBox*>(ptr);
    }

    void initOwnedString(std::string_view text) noexcept {
        if (text.size() <= kSmallStringMax) {
            kind_ = VariantKind::OwnedString;
            flags_ = 0;
            size_ = static_cast<u16>(text.size());
            aux_ = 0;
            if (!text.empty()) {
                std::memcpy(storage_, text.data(), text.size());
            }
            storage_[text.size()] = 0;
        } else {
            detail::HeapStringBox* box = detail::allocHeapString(text);
            if (box != nullptr) {
                kind_ = VariantKind::OwnedString;
                flags_ = kFlagHeapAllocated;
                size_ = 0;
                aux_ = 0;
                std::memcpy(storage_, &box, sizeof(void*));
            }
        }
    }

    void copyFrom(const Variant& other) noexcept {
        if (CY_LIKELY(!other.isHeapAllocated())) {
            std::memcpy(storage_, other.storage_, sizeof(storage_));
            kind_ = other.kind_;
            flags_ = other.flags_;
            size_ = other.size_;
            aux_ = other.aux_;
            return;
        }
        copyHeapFrom(other);
    }

    void destroyHeapIfNeeded() noexcept {
        if (CY_UNLIKELY(isHeapAllocated())) {
            destroyHeapSlow();
        }
    }

    CYSIGYR_API void copyHeapFrom(const Variant& other) noexcept;
    CYSIGYR_API void destroyHeapSlow() noexcept;

    alignas(8) u8 storage_[kSboCapacity]{};
    VariantKind kind_ = VariantKind::Void;
    u8 flags_ = 0;
    u16 size_ = 0;
    u32 aux_ = 0;
};

static_assert(sizeof(Variant) == 32 && alignof(Variant) == 8,
              "CySigyr ABI contract: Variant must be exactly 32 bytes (8-byte aligned)");

inline cysokl::Result<Variant> ScriptCallable::call(cysokl::Span<const Variant> args) const noexcept {
    if (block_ == nullptr) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Null ScriptCallable");
    }
    if (block_->valid.load(std::memory_order_acquire) == 0) {
        return cysokl::Status(cysokl::ErrorCode::InvalidState, "ScriptCallable was invalidated (its script is gone)");
    }
    return block_->ops->call(block_->target, args);
}

} // namespace cysigyr
