// CySigyr - Types.h
// Stable XXH64 identifiers (TypeId, ModuleId, FieldId, MethodId, SignalId), EntityHandle,
// compact built-in math PODs for zero-alloc Variant SBO, and canonical type-name traits.
//
// CySigyr NEVER uses typeid(T).name() or compiler-dependent function signatures for TypeId:
// every reflected type has an explicit canonical name hashed with CySokl XXH64.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysokl/containers/Vector.h"
#include "cysokl/hash/Hash.h"
#include "cysokl/hash/Name.h"
#include "cysokl/types/Primitives.h"
#include "cysokl/text/String.h"
#include "cysokl/types/Uuid.h"

#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <type_traits>

namespace cysigyr {

using cysokl::byte;
using cysokl::f32;
using cysokl::f64;
using cysokl::i16;
using cysokl::i32;
using cysokl::i64;
using cysokl::i8;
using cysokl::iptr;
using cysokl::isize;
using cysokl::u16;
using cysokl::u32;
using cysokl::u64;
using cysokl::u8;
using cysokl::uptr;
using cysokl::usize;

// ---------------------------------------------------------------------------------------------------
// Compact built-in math value types (trivially copyable, fit in Variant's 24-byte SBO payload)
// ---------------------------------------------------------------------------------------------------
struct Vec2f {
    f32 x = 0.0f;
    f32 y = 0.0f;
    friend constexpr bool operator==(const Vec2f&, const Vec2f&) noexcept = default;
};

struct Vec3f {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;
    friend constexpr bool operator==(const Vec3f&, const Vec3f&) noexcept = default;
};

struct Vec4f {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;
    f32 w = 0.0f;
    friend constexpr bool operator==(const Vec4f&, const Vec4f&) noexcept = default;
};

struct Quatf {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;
    f32 w = 1.0f;
    friend constexpr bool operator==(const Quatf&, const Quatf&) noexcept = default;
};

struct DVec3 {
    f64 x = 0.0;
    f64 y = 0.0;
    f64 z = 0.0;
    friend constexpr bool operator==(const DVec3&, const DVec3&) noexcept = default;
};

static_assert(sizeof(Vec2f) == 8 && std::is_trivially_copyable_v<Vec2f>);
static_assert(sizeof(Vec3f) == 12 && std::is_trivially_copyable_v<Vec3f>);
static_assert(sizeof(Vec4f) == 16 && std::is_trivially_copyable_v<Vec4f>);
static_assert(sizeof(Quatf) == 16 && std::is_trivially_copyable_v<Quatf>);
static_assert(sizeof(DVec3) == 24 && std::is_trivially_copyable_v<DVec3>);

// ---------------------------------------------------------------------------------------------------
// EntityHandle (opaque 64-bit runtime entity/object handle)
// ---------------------------------------------------------------------------------------------------
class EntityHandle {
public:
    constexpr EntityHandle() noexcept = default;
    constexpr explicit EntityHandle(u64 raw) noexcept : raw_(raw) {}

    [[nodiscard]] constexpr u64 raw() const noexcept { return raw_; }
    [[nodiscard]] constexpr bool isValid() const noexcept { return raw_ != 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return raw_ != 0; }

    friend constexpr bool operator==(EntityHandle, EntityHandle) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(EntityHandle a, EntityHandle b) noexcept {
        return a.raw_ <=> b.raw_;
    }

private:
    u64 raw_ = 0;
};

static_assert(sizeof(EntityHandle) == 8 && std::is_trivially_copyable_v<EntityHandle>);

// ---------------------------------------------------------------------------------------------------
// Canonical type name lookup (explicit trait OR ADL tag, NEVER typeid(T).name())
// ---------------------------------------------------------------------------------------------------
template <typename T>
struct TypeTag {};

template <typename T>
struct TypeNameTrait {
    static constexpr bool kDefined = false;
    static constexpr std::string_view name{};
};

/// Secondary trait populated automatically by CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM at global scope,
/// allowing both header CYSIGYR_DECLARE_TYPE_NAME and .cpp CYSIGYR_REFLECT to coexist cleanly.
template <typename T>
struct ReflectTypeNameTrait {
    static constexpr bool kDefined = false;
    static constexpr std::string_view name{};
};

namespace detail {

template <typename T>
concept HasAdlTypeName = requires {
    { cysigyrCanonicalTypeName(TypeTag<T>{}) } noexcept -> std::convertible_to<std::string_view>;
};

template <typename T>
struct AlwaysFalse : std::false_type {};

template <typename T>
inline constexpr bool kIsCharLike = std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
                                    std::is_same_v<T, char8_t> || std::is_same_v<T, char16_t> ||
                                    std::is_same_v<T, char32_t>;

template <typename T>
inline constexpr bool kIsFixedWidthInteger =
    std::is_same_v<T, i8> || std::is_same_v<T, i16> || std::is_same_v<T, i32> || std::is_same_v<T, i64> ||
    std::is_same_v<T, u8> || std::is_same_v<T, u16> || std::is_same_v<T, u32> || std::is_same_v<T, u64>;

/// True for integer types that are distinct from the fixed-width aliases on this platform
/// (`long` / `unsigned long` on Windows, `long long` / `unsigned long long` on LP64 Unix).
template <typename T>
inline constexpr bool kIsNonFixedInteger =
    std::is_integral_v<T> && !std::is_same_v<T, bool> && !kIsCharLike<T> && !kIsFixedWidthInteger<T>;

template <typename T>
struct FixedIntegerFor {
    using type = std::conditional_t<
        std::is_signed_v<T>,
        std::conditional_t<sizeof(T) == 1, i8, std::conditional_t<sizeof(T) == 2, i16, std::conditional_t<sizeof(T) == 4, i32, i64>>>,
        std::conditional_t<sizeof(T) == 1, u8, std::conditional_t<sizeof(T) == 2, u16, std::conditional_t<sizeof(T) == 4, u32, u64>>>>;
};

/// Fixed-width alias with the same size and signedness as the integer type `T`.
template <typename T>
using FixedIntegerOf = typename FixedIntegerFor<T>::type;

[[nodiscard]] constexpr u64 stableHashNonZero(std::string_view text) noexcept {
    if (text.empty()) {
        return 0;
    }
    const u64 h = cysokl::xxh64(text);
    return h != 0 ? h : 1ull;
}

} // namespace detail

template <typename T>
concept HasCanonicalTypeName =
    TypeNameTrait<std::remove_cvref_t<T>>::kDefined || ReflectTypeNameTrait<std::remove_cvref_t<T>>::kDefined ||
    detail::HasAdlTypeName<std::remove_cvref_t<T>> || detail::kIsNonFixedInteger<std::remove_cvref_t<T>>;

/// Returns the canonical, platform-independent type name of T.
/// Fails to compile if T has no explicit canonical name (prevents accidental compiler-specific names).
template <typename T>
[[nodiscard]] constexpr std::string_view canonicalTypeName() noexcept {
    using Bare = std::remove_cvref_t<T>;
    if constexpr (TypeNameTrait<Bare>::kDefined) {
        return TypeNameTrait<Bare>::name;
    } else if constexpr (ReflectTypeNameTrait<Bare>::kDefined) {
        return ReflectTypeNameTrait<Bare>::name;
    } else if constexpr (detail::HasAdlTypeName<Bare>) {
        return cysigyrCanonicalTypeName(TypeTag<Bare>{});
    } else if constexpr (detail::kIsNonFixedInteger<Bare>) {
        // `long` / `long long` share the canonical name of the fixed-width alias of the same size.
        return canonicalTypeName<detail::FixedIntegerOf<Bare>>();
    } else {
        static_assert(detail::AlwaysFalse<Bare>::value,
                      "CySigyr: type has no canonical name. Declare one with CYSIGYR_DECLARE_TYPE_NAME(T, \"ns.Name\") "
                      "or CYSIGYR_REFLECT(T, \"ns.Name\"). CySigyr never falls back to typeid(T).name().");
        return {};
    }
}

// ---------------------------------------------------------------------------------------------------
// Strong stable identifiers (XXH64)
// ---------------------------------------------------------------------------------------------------

/// Stable 64-bit type identifier (XXH64 of canonical name). 0 is invalid.
class TypeId {
public:
    constexpr TypeId() noexcept = default;

    [[nodiscard]] static constexpr TypeId fromName(std::string_view canonicalName) noexcept {
        return TypeId(detail::stableHashNonZero(canonicalName));
    }

    /// Compile-time constant (backed by `detail::kTypeIdOf<T>`): never hashes at runtime, even in Debug.
    template <typename T>
    [[nodiscard]] static constexpr TypeId of() noexcept;

    [[nodiscard]] static constexpr TypeId fromValue(u64 value) noexcept { return TypeId(value); }

    [[nodiscard]] constexpr u64 value() const noexcept { return value_; }
    [[nodiscard]] constexpr u64 hash() const noexcept { return value_; }
    [[nodiscard]] constexpr bool isValid() const noexcept { return value_ != 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return value_ != 0; }

    friend constexpr bool operator==(TypeId, TypeId) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(TypeId a, TypeId b) noexcept { return a.value_ <=> b.value_; }

private:
    constexpr explicit TypeId(u64 value) noexcept : value_(value) {}
    u64 value_ = 0;
};

static_assert(sizeof(TypeId) == 8 && std::is_trivially_copyable_v<TypeId>);

namespace detail {

/// Constant-initialized TypeId per type: guarantees the XXH64 hash is folded at compile time.
template <typename T>
inline constexpr TypeId kTypeIdOf = TypeId::fromName(canonicalTypeName<T>());

} // namespace detail

template <typename T>
constexpr TypeId TypeId::of() noexcept {
    return detail::kTypeIdOf<std::remove_cvref_t<T>>;
}

/// Stable 64-bit module identifier for DLL/plugin Hot-Reload ownership. 0 is invalid.
class ModuleId {
public:
    constexpr ModuleId() noexcept = default;

    [[nodiscard]] static constexpr ModuleId fromName(std::string_view moduleName) noexcept {
        return ModuleId(detail::stableHashNonZero(moduleName));
    }

    [[nodiscard]] static constexpr ModuleId fromValue(u64 value) noexcept { return ModuleId(value); }

    [[nodiscard]] constexpr u64 value() const noexcept { return value_; }
    [[nodiscard]] constexpr u64 hash() const noexcept { return value_; }
    [[nodiscard]] constexpr bool isValid() const noexcept { return value_ != 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return value_ != 0; }

    friend constexpr bool operator==(ModuleId, ModuleId) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(ModuleId a, ModuleId b) noexcept { return a.value_ <=> b.value_; }

private:
    constexpr explicit ModuleId(u64 value) noexcept : value_(value) {}
    u64 value_ = 0;
};

static_assert(sizeof(ModuleId) == 8 && std::is_trivially_copyable_v<ModuleId>);

inline constexpr ModuleId kDefaultModuleId = ModuleId::fromName("cysigyr.default");

/// Stable 32-bit field identifier (explicit serialization tag or derived XXH64 low 32 bits).
class FieldId {
public:
    constexpr FieldId() noexcept = default;
    constexpr explicit FieldId(u32 value) noexcept : value_(value) {}

    [[nodiscard]] static constexpr FieldId fromName(std::string_view name) noexcept {
        if (name.empty()) {
            return FieldId(0);
        }
        const u32 h = static_cast<u32>(cysokl::xxh64(name) & 0xFFFFFFFFull);
        return FieldId(h != 0 ? h : 1u);
    }

    [[nodiscard]] constexpr u32 value() const noexcept { return value_; }
    [[nodiscard]] constexpr bool isValid() const noexcept { return value_ != 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return value_ != 0; }

    friend constexpr bool operator==(FieldId, FieldId) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(FieldId a, FieldId b) noexcept { return a.value_ <=> b.value_; }

private:
    u32 value_ = 0;
};

static_assert(sizeof(FieldId) == 4 && std::is_trivially_copyable_v<FieldId>);

/// Stable 64-bit method identifier (XXH64 of method name).
class MethodId {
public:
    constexpr MethodId() noexcept = default;

    [[nodiscard]] static constexpr MethodId fromName(std::string_view name) noexcept {
        return MethodId(detail::stableHashNonZero(name));
    }

    [[nodiscard]] static constexpr MethodId fromValue(u64 value) noexcept { return MethodId(value); }

    [[nodiscard]] constexpr u64 value() const noexcept { return value_; }
    [[nodiscard]] constexpr u64 hash() const noexcept { return value_; }
    [[nodiscard]] constexpr bool isValid() const noexcept { return value_ != 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return value_ != 0; }

    friend constexpr bool operator==(MethodId, MethodId) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(MethodId a, MethodId b) noexcept { return a.value_ <=> b.value_; }

private:
    constexpr explicit MethodId(u64 value) noexcept : value_(value) {}
    u64 value_ = 0;
};

static_assert(sizeof(MethodId) == 8 && std::is_trivially_copyable_v<MethodId>);

/// Stable 64-bit signal identifier (XXH64 of signal name).
class SignalId {
public:
    constexpr SignalId() noexcept = default;

    [[nodiscard]] static constexpr SignalId fromName(std::string_view name) noexcept {
        return SignalId(detail::stableHashNonZero(name));
    }

    [[nodiscard]] static constexpr SignalId fromValue(u64 value) noexcept { return SignalId(value); }

    [[nodiscard]] constexpr u64 value() const noexcept { return value_; }
    [[nodiscard]] constexpr u64 hash() const noexcept { return value_; }
    [[nodiscard]] constexpr bool isValid() const noexcept { return value_ != 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return value_ != 0; }

    friend constexpr bool operator==(SignalId, SignalId) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(SignalId a, SignalId b) noexcept { return a.value_ <=> b.value_; }

private:
    constexpr explicit SignalId(u64 value) noexcept : value_(value) {}
    u64 value_ = 0;
};

static_assert(sizeof(SignalId) == 8 && std::is_trivially_copyable_v<SignalId>);

/// Convenience alias for TypeId::of<T>().
template <typename T>
[[nodiscard]] constexpr TypeId typeIdOf() noexcept {
    return TypeId::of<T>();
}

} // namespace cysigyr

/// Pins the canonical, cross-platform type name of `Type` at global scope.
#define CYSIGYR_DECLARE_TYPE_NAME(Type, CanonicalName)                                             \
    template <>                                                                                    \
    struct cysigyr::TypeNameTrait<Type> {                                                          \
        [[maybe_unused]] static constexpr bool kDefined = true;                                    \
        [[maybe_unused]] static constexpr ::std::string_view name{CanonicalName};                  \
    }

// Built-in canonical type names (stable across all compilers, OSes and DLLs).
CYSIGYR_DECLARE_TYPE_NAME(void, "void");
CYSIGYR_DECLARE_TYPE_NAME(bool, "bool");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::i8, "i8");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::i16, "i16");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::i32, "i32");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::i64, "i64");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::u8, "u8");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::u16, "u16");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::u32, "u32");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::u64, "u64");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::f32, "f32");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::f64, "f64");
CYSIGYR_DECLARE_TYPE_NAME(cysokl::Name, "cysokl.Name");
CYSIGYR_DECLARE_TYPE_NAME(cysokl::Uuid, "cysokl.Uuid");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::EntityHandle, "cysigyr.EntityHandle");
CYSIGYR_DECLARE_TYPE_NAME(std::string_view, "string_view");
CYSIGYR_DECLARE_TYPE_NAME(std::string, "string");
CYSIGYR_DECLARE_TYPE_NAME(cysokl::String, "cysokl.String");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::Vec2f, "cysigyr.Vec2f");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::Vec3f, "cysigyr.Vec3f");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::Vec4f, "cysigyr.Vec4f");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::Quatf, "cysigyr.Quatf");
CYSIGYR_DECLARE_TYPE_NAME(cysigyr::DVec3, "cysigyr.DVec3");
CYSIGYR_DECLARE_TYPE_NAME(void*, "ptr");
CYSIGYR_DECLARE_TYPE_NAME(const void*, "const_ptr");

namespace cysigyr {
namespace detail {

/// "cysokl.Vector<" + canonical name of T + ">", built at compile time.
template <typename T>
struct VectorTypeName {
    static constexpr std::string_view kPrefix{"cysokl.Vector<"};
    static constexpr std::string_view kElement = canonicalTypeName<T>();
    static constexpr usize kSize = kPrefix.size() + kElement.size() + 1;

    static constexpr std::array<char, kSize> build() noexcept {
        std::array<char, kSize> out{};
        usize at = 0;
        for (const char c : kPrefix) {
            out[at++] = c;
        }
        for (const char c : kElement) {
            out[at++] = c;
        }
        out[at] = '>';
        return out;
    }

    static constexpr std::array<char, kSize> kChars = build();
};

} // namespace detail

/// cysokl::Vector<T> (any element with a canonical name) is named "cysokl.Vector<element>", e.g.
/// "cysokl.Vector<f32>": a field of that type can be reflected without declaring each instantiation.
template <typename T>
    requires HasCanonicalTypeName<T>
struct TypeNameTrait<cysokl::SmallVector<T, 0, cysokl::GlobalAllocator>> {
    static constexpr bool kDefined = true;
    static constexpr std::string_view name{detail::VectorTypeName<T>::kChars.data(), detail::VectorTypeName<T>::kSize};
};

} // namespace cysigyr

template <>
struct std::hash<cysigyr::TypeId> {
    std::size_t operator()(cysigyr::TypeId id) const noexcept { return static_cast<std::size_t>(id.hash()); }
};

template <>
struct std::hash<cysigyr::ModuleId> {
    std::size_t operator()(cysigyr::ModuleId id) const noexcept { return static_cast<std::size_t>(id.hash()); }
};

template <>
struct std::hash<cysigyr::FieldId> {
    std::size_t operator()(cysigyr::FieldId id) const noexcept { return static_cast<std::size_t>(id.value()); }
};

template <>
struct std::hash<cysigyr::MethodId> {
    std::size_t operator()(cysigyr::MethodId id) const noexcept { return static_cast<std::size_t>(id.hash()); }
};

template <>
struct std::hash<cysigyr::SignalId> {
    std::size_t operator()(cysigyr::SignalId id) const noexcept { return static_cast<std::size_t>(id.hash()); }
};

template <>
struct std::hash<cysigyr::EntityHandle> {
    std::size_t operator()(cysigyr::EntityHandle h) const noexcept { return static_cast<std::size_t>(h.raw()); }
};
