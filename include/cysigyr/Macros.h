// CySigyr - Macros.h
// Total & granular compile-out switches and reflection declaration macros.
//
// Compile-out modes:
//   - CYSIGYR_ENABLED=0 : All CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM blocks compile to
//     uninstantiated no-op templates (0 bytes metadata, 0 global tables, 0 runtime linkage).
//     Linking ONLY CySigyr::Headers is sufficient.
//   - CYSIGYR_WITH_EDITOR_META=0 : CYSIGYR_EDITOR_META(...) discards all category/tooltip
//     string literals in the preprocessor (0 editor strings in Shipping binaries).
//   - CYSIGYR_WITH_SCRIPT_BINDINGS=0 : method/signal bindings compile to constexpr no-ops
//     (0 method thunks instantiated for 100% pure C++ builds).
//   - CYSIGYR_WITH_SERIALIZATION_META=0 : serialization version/migration metadata stripped.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Attributes.h"
#include "cysigyr/core/Config.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Version.h"
#include "cysokl/platform/Macros.h"

#include <initializer_list>
#include <string_view>

// ---------------------------------------------------------------------------------------------------
// Granular metadata macros
// ---------------------------------------------------------------------------------------------------
#if CYSIGYR_WITH_EDITOR_META
#define CYSIGYR_EDITOR_META(...) ::cysigyr::makeEditorMeta(__VA_ARGS__)
#else
#define CYSIGYR_EDITOR_META(...) ::cysigyr::EmptyEditorMetaTag{}
#endif

#if CYSIGYR_WITH_SERIALIZATION_META
#define CYSIGYR_SERIALIZATION_META(...) ::cysigyr::makeSerializationMeta(__VA_ARGS__)
#else
#define CYSIGYR_SERIALIZATION_META(...) ::cysigyr::EmptySerializationMetaTag{}
#endif

// Optional per-TU module identifier for static CYSIGYR_REFLECT registrations.
#if defined(CYSIGYR_CURRENT_MODULE_NAME)
#define CYSIGYR_DETAIL_CURRENT_MODULE_ID() ::cysigyr::ModuleId::fromName(CYSIGYR_CURRENT_MODULE_NAME)
#else
#define CYSIGYR_DETAIL_CURRENT_MODULE_ID() ::cysigyr::kDefaultModuleId
#endif

// ---------------------------------------------------------------------------------------------------
// Zero-cost compile-out stub builders (header-only, no CySigyr::Core linkage required)
// ---------------------------------------------------------------------------------------------------
namespace cysigyr::detail {

struct NullMemberBuilder {
    template <typename... Args>
    constexpr NullMemberBuilder& editor(Args&&...) noexcept {
        return *this;
    }
    template <typename... Args>
    constexpr NullMemberBuilder& flags(Args&&...) noexcept {
        return *this;
    }
    template <typename... Args>
    constexpr NullMemberBuilder& serialization(Args&&...) noexcept {
        return *this;
    }
    template <typename... Args>
    constexpr NullMemberBuilder& attribute(Args&&...) noexcept {
        return *this;
    }
    template <typename... Args>
    constexpr NullMemberBuilder& scriptAttribute(Args&&...) noexcept {
        return *this;
    }
    template <typename... Args>
    constexpr NullMemberBuilder& defaultValue(Args&&...) noexcept {
        return *this;
    }
    template <typename... Args>
    constexpr NullMemberBuilder& paramDefault(Args&&...) noexcept {
        return *this;
    }
    template <typename... Args>
    constexpr NullMemberBuilder& description(Args&&...) noexcept {
        return *this;
    }
};

struct NullTypeBuilder {
    template <auto MemberPtr, typename... Args>
    constexpr NullMemberBuilder field(std::string_view, Args&&...) noexcept {
        return {};
    }

    template <typename Getter, typename Setter, typename... Args>
    constexpr NullMemberBuilder property(std::string_view, Getter&&, Setter&&, Args&&...) noexcept {
        return {};
    }

    template <auto MethodPtr>
    constexpr NullMemberBuilder method(std::string_view,
                                       std::initializer_list<std::string_view> = {}) noexcept {
        return {};
    }

    template <typename... SigArgs>
    constexpr NullMemberBuilder signal(std::string_view,
                                       std::initializer_list<std::string_view> = {}) noexcept {
        return {};
    }

    template <auto MemberSignalPtr>
    constexpr NullMemberBuilder signal(std::string_view,
                                       std::initializer_list<std::string_view> = {}) noexcept {
        return {};
    }

    template <typename BaseType>
    constexpr NullTypeBuilder& base() noexcept {
        return *this;
    }

    template <typename... Args>
    constexpr NullTypeBuilder& flags(Args&&...) noexcept {
        return *this;
    }

    template <typename... Args>
    constexpr NullTypeBuilder& editor(Args&&...) noexcept {
        return *this;
    }

    template <typename... Args>
    constexpr NullTypeBuilder& attribute(Args&&...) noexcept {
        return *this;
    }

    template <typename... Args>
    constexpr NullTypeBuilder& scriptAttribute(Args&&...) noexcept {
        return *this;
    }

    template <typename... Args>
    constexpr NullTypeBuilder& factory(Args&&...) noexcept {
        return *this;
    }
};

struct NullEnumBuilder {
    template <typename E, typename... Args>
    constexpr NullEnumBuilder& value(std::string_view, E, Args&&...) noexcept {
        return *this;
    }

    constexpr NullEnumBuilder& bitflags(bool = true) noexcept { return *this; }

    template <typename... Args>
    constexpr NullEnumBuilder& flags(Args&&...) noexcept {
        return *this;
    }

    template <typename... Args>
    constexpr NullEnumBuilder& editor(Args&&...) noexcept {
        return *this;
    }

    template <typename... Args>
    constexpr NullEnumBuilder& attribute(Args&&...) noexcept {
        return *this;
    }

    template <typename... Args>
    constexpr NullEnumBuilder& scriptAttribute(Args&&...) noexcept {
        return *this;
    }
};

} // namespace cysigyr::detail

// ---------------------------------------------------------------------------------------------------
// Reflection declaration macros
// ---------------------------------------------------------------------------------------------------
#if !CYSIGYR_ENABLED

/// Compiles completely away when CYSIGYR_ENABLED=0: uninstantiated template, 0 bytes emitted,
/// 0 static initializers, 0 runtime dependency on CySigyr::Core.
#define CYSIGYR_REFLECT(Type, CanonicalName)                                                       \
    template <typename CySigyrDisabledTag_ = void>                                                 \
    [[maybe_unused]] static inline void CY_ANON_VAR(cysigyrDisabledReflect_)(                      \
        [[maybe_unused]] ::cysigyr::detail::NullTypeBuilder& type) noexcept

#define CYSIGYR_REFLECT_IN_MODULE(ModuleIdExpr, Type, CanonicalName)                               \
    CYSIGYR_REFLECT(Type, CanonicalName)

#define CYSIGYR_REFLECT_ENUM(EnumType, CanonicalName)                                              \
    template <typename CySigyrDisabledTag_ = void>                                                 \
    [[maybe_unused]] static inline void CY_ANON_VAR(cysigyrDisabledReflectEnum_)(                  \
        [[maybe_unused]] ::cysigyr::detail::NullEnumBuilder& enumType) noexcept

#define CYSIGYR_REFLECT_ENUM_IN_MODULE(ModuleIdExpr, EnumType, CanonicalName)                      \
    CYSIGYR_REFLECT_ENUM(EnumType, CanonicalName)

#else // CYSIGYR_ENABLED == 1

#include "cysigyr/reflect/TypeBuilder.h"

#define CYSIGYR_DETAIL_REFLECT_IMPL(UniqueId, ModuleIdExpr, Type, CanonicalName)                   \
    template <>                                                                                    \
    struct cysigyr::ReflectTypeNameTrait<Type> {                                                   \
        [[maybe_unused]] static constexpr bool kDefined = true;                                    \
        [[maybe_unused]] static constexpr ::std::string_view name{CanonicalName};                  \
    };                                                                                             \
    static_assert(!::cysigyr::TypeNameTrait<Type>::kDefined ||                                     \
                      ::cysigyr::TypeNameTrait<Type>::name == ::std::string_view{CanonicalName},   \
                  "CySigyr: CYSIGYR_REFLECT canonical name disagrees with CYSIGYR_DECLARE_TYPE_NAME"); \
    static void CY_CONCAT(cysigyrReflectFn_, UniqueId)(::cysigyr::TypeBuilder<Type> & type);       \
    static ::cysigyr::detail::StaticTypeRegistrar<Type> CY_CONCAT(                                 \
        cysigyrReflectReg_, UniqueId)((ModuleIdExpr), (CanonicalName),                             \
                                      &CY_CONCAT(cysigyrReflectFn_, UniqueId));                    \
    static void CY_CONCAT(cysigyrReflectFn_, UniqueId)(::cysigyr::TypeBuilder<Type> & type)

#define CYSIGYR_REFLECT(Type, CanonicalName)                                                       \
    CYSIGYR_DETAIL_REFLECT_IMPL(__COUNTER__, CYSIGYR_DETAIL_CURRENT_MODULE_ID(), Type, CanonicalName)

#define CYSIGYR_REFLECT_IN_MODULE(ModuleIdExpr, Type, CanonicalName)                               \
    CYSIGYR_DETAIL_REFLECT_IMPL(__COUNTER__, (ModuleIdExpr), Type, CanonicalName)

#define CYSIGYR_DETAIL_REFLECT_ENUM_IMPL(UniqueId, ModuleIdExpr, EnumType, CanonicalName)          \
    template <>                                                                                    \
    struct cysigyr::ReflectTypeNameTrait<EnumType> {                                               \
        [[maybe_unused]] static constexpr bool kDefined = true;                                    \
        [[maybe_unused]] static constexpr ::std::string_view name{CanonicalName};                  \
    };                                                                                             \
    static_assert(!::cysigyr::TypeNameTrait<EnumType>::kDefined ||                                 \
                      ::cysigyr::TypeNameTrait<EnumType>::name == ::std::string_view{CanonicalName}, \
                  "CySigyr: CYSIGYR_REFLECT_ENUM canonical name disagrees with CYSIGYR_DECLARE_TYPE_NAME"); \
    static void CY_CONCAT(cysigyrReflectEnumFn_, UniqueId)(                                        \
        ::cysigyr::EnumBuilder<EnumType> & enumType);                                              \
    static ::cysigyr::detail::StaticEnumRegistrar<EnumType> CY_CONCAT(                             \
        cysigyrReflectEnumReg_, UniqueId)((ModuleIdExpr), (CanonicalName),                         \
                                          &CY_CONCAT(cysigyrReflectEnumFn_, UniqueId));            \
    static void CY_CONCAT(cysigyrReflectEnumFn_, UniqueId)(                                        \
        ::cysigyr::EnumBuilder<EnumType> & enumType)

#define CYSIGYR_REFLECT_ENUM(EnumType, CanonicalName)                                              \
    CYSIGYR_DETAIL_REFLECT_ENUM_IMPL(__COUNTER__, CYSIGYR_DETAIL_CURRENT_MODULE_ID(), EnumType,    \
                                     CanonicalName)

#define CYSIGYR_REFLECT_ENUM_IN_MODULE(ModuleIdExpr, EnumType, CanonicalName)                      \
    CYSIGYR_DETAIL_REFLECT_ENUM_IMPL(__COUNTER__, (ModuleIdExpr), EnumType, CanonicalName)

#endif // CYSIGYR_ENABLED
