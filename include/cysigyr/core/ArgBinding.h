// CySigyr - ArgBinding.h
// Binding of Variant arguments to C++ parameters, shared by method thunks (TypeBuilder) and ScriptFunction:
//   - `const T&` of a boxed type (HeapObject) binds directly to the box payload or to the TypedPtr /
//     ConstTypedPtr target when the TypeId matches exactly: no copy, no allocation;
//   - `T&` is the caller's own object, the target of a TypedPtr of exactly this type: what the function writes
//     there, the caller sees. Any other argument (a value, a read-only pointer, a number for an `i32&`) is refused:
//     there would be nowhere to write;
//   - `const Variant&` binds to the argument itself;
//   - anything else is converted with Variant::extract<T>() (numeric widening / narrowing, enums, strings).
// And the reverse, for calls from C++ into a callable: argument -> Variant without allocation where possible.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysokl/containers/Span.h"
#include "cysokl/types/Status.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

namespace cysigyr::detail {

template <typename P, typename Bare = std::remove_cvref_t<P>, bool = HasCanonicalTypeName<Bare>>
inline constexpr bool kBindsInPlace = false;

template <typename P, typename Bare>
inline constexpr bool kBindsInPlace<P, Bare, true> =
    std::is_lvalue_reference_v<P> && std::is_const_v<std::remove_reference_t<P>> && kVariantBoxesOnHeap<Bare>;

/// `T&`: a parameter that the function may write to.
template <typename P>
inline constexpr bool kWritesToCaller =
    std::is_lvalue_reference_v<P> && !std::is_const_v<std::remove_reference_t<P>>;

/// Whether a TypedPtr can say that it points at a T: T has a canonical name, and shares it with no other C++ type
/// (every ScriptFunction is a "cysigyr.Callable", `long` is an "i32" or an "i64").
template <typename T>
inline constexpr bool kNameIsItsOwn = HasCanonicalTypeName<T> && !IsScriptFunction<T>::value && !kIsNonFixedInteger<T>;

template <typename P>
constexpr void requireWritableParam() noexcept {
    static_assert(kNameIsItsOwn<std::remove_cvref_t<P>>,
                  "CySigyr: a T& parameter needs a T that a typed pointer can designate (not a Variant, a "
                  "ScriptFunction, a pointer, or a long / long long): take it by value or by const reference");
}

/// One bound parameter of type P (as declared: `T`, `const T&`, `T&&`; `T&` below).
template <typename P>
class BoundArg {
public:
    using Bare = std::remove_cvref_t<P>;
    static constexpr bool kIsVariantRef =
        std::is_same_v<Bare, Variant> && std::is_lvalue_reference_v<P> && std::is_const_v<std::remove_reference_t<P>>;
    static constexpr bool kByPointer = kIsVariantRef || kBindsInPlace<P>;

    [[nodiscard]] cysokl::Status bind(const Variant& v) noexcept {
        if constexpr (kIsVariantRef) {
            ptr_ = &v;
            return cysokl::Status::success();
        } else {
            if constexpr (kBindsInPlace<P>) {
                if (const Bare* p = v.template tryView<Bare>()) {
                    ptr_ = p;
                    return cysokl::Status::success();
                }
            }
            auto extracted = v.template extract<Bare>();
            if (extracted.failed()) {
                return extracted.status();
            }
            value_.emplace(std::move(extracted).value());
            if constexpr (kByPointer) {
                ptr_ = &*value_;
            }
            return cysokl::Status::success();
        }
    }

    /// The bound value, in the form the parameter takes.
    [[nodiscard]] decltype(auto) get() noexcept {
        if constexpr (kByPointer) {
            return static_cast<const Bare&>(*ptr_);
        } else if constexpr (std::is_lvalue_reference_v<P>) {
            return static_cast<Bare&>(*value_);
        } else {
            return static_cast<Bare&&>(*value_);
        }
    }

private:
    const Bare* ptr_ = nullptr;
    std::optional<Bare> value_;
};

/// `T&`: the caller's object, or no call.
template <typename P>
    requires kWritesToCaller<P>
class BoundArg<P> {
public:
    using Bare = std::remove_cvref_t<P>;

    [[nodiscard]] cysokl::Status bind(const Variant& v) noexcept {
        requireWritableParam<P>();
        ptr_ = v.template tryGet<Bare*>().value_or(nullptr);
        if (ptr_ == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument,
                                  "A T& parameter takes a pointer to a writable object of its exact type "
                                  "(Variant::fromPtr), not a value");
        }
        return cysokl::Status::success();
    }

    [[nodiscard]] Bare& get() noexcept { return *ptr_; }

private:
    Bare* ptr_ = nullptr;
};

/// Binds `args[I]` to each parameter, stopping at the first failure.
template <typename... Params>
class BoundArgs {
public:
    [[nodiscard]] cysokl::Status bind(cysokl::Span<const Variant> args) noexcept {
        return bindImpl(args, std::index_sequence_for<Params...>{});
    }

    [[nodiscard]] std::tuple<BoundArg<Params>...>& args() noexcept { return bound_; }

    /// Calls `fn` with the bound arguments.
    template <typename F>
    decltype(auto) apply(F&& fn) {
        return applyImpl(std::forward<F>(fn), std::index_sequence_for<Params...>{});
    }

private:
    template <usize... I>
    cysokl::Status bindImpl([[maybe_unused]] cysokl::Span<const Variant> args, std::index_sequence<I...>) noexcept {
        cysokl::Status status = cysokl::Status::success();
        ((status.ok() ? (void)(status = std::get<I>(bound_).bind(args[I])) : (void)0), ...);
        return status;
    }

    template <typename F, usize... I>
    decltype(auto) applyImpl(F&& fn, std::index_sequence<I...>) {
        return std::forward<F>(fn)(std::get<I>(bound_).get()...);
    }

    std::tuple<BoundArg<Params>...> bound_;
};

/// What BoundArg<P>::bind would answer, without copying a string or a boxed object.
template <typename P>
[[nodiscard]] cysokl::Status checkArg(const Variant& v) noexcept {
    using Bare = std::remove_cvref_t<P>;
    if constexpr (kWritesToCaller<P>) {
        return BoundArg<P>{}.bind(v);
    } else {
        if constexpr (std::is_same_v<Bare, std::string> || std::is_same_v<Bare, cysokl::String> ||
                      std::is_same_v<Bare, std::string_view>) {
            if (v.asStringView().has_value()) {
                return cysokl::Status::success();
            }
        } else if constexpr (kVariantBoxesOnHeap<Bare> && HasCanonicalTypeName<Bare>) {
            if (v.template tryView<Bare>() != nullptr) {
                return cysokl::Status::success();
            }
        }
        return v.template extract<Bare>().status();
    }
}

/// checkArg for each parameter of a std::tuple<Params...>, stopping at the first failure. `args` has one per parameter.
template <typename ParamsTuple>
[[nodiscard]] cysokl::Status checkArgs([[maybe_unused]] cysokl::Span<const Variant> args) noexcept {
    return [&]<usize... I>(std::index_sequence<I...>) noexcept {
        cysokl::Status status = cysokl::Status::success();
        ((status.ok() ? (void)(status = checkArg<std::tuple_element_t<I, ParamsTuple>>(args[I])) : (void)0), ...);
        return status;
    }(std::make_index_sequence<std::tuple_size_v<ParamsTuple>>{});
}

/// Argument -> Variant for a call from C++ into a callable. Valid for the duration of the call only: strings
/// become string views, boxed types become ConstTypedPtr views, any `T&` becomes a TypedPtr to the caller's object:
/// no copy, no allocation. Variant::extract<T>() copies from a view of a boxed type, and BoundArg binds to it.
template <typename P, typename A>
[[nodiscard]] Variant argToVariant(A&& arg) noexcept {
    using Bare = std::remove_cvref_t<P>;
    if constexpr (kWritesToCaller<P>) {
        requireWritableParam<P>();
        return Variant::fromPtr(std::addressof(arg));
    } else if constexpr (std::is_same_v<Bare, std::string>) {
        return Variant(std::string_view(arg));
    } else if constexpr (std::is_same_v<Bare, cysokl::String>) {
        return Variant(arg.view());
    } else if constexpr (kVariantBoxesOnHeap<Bare>) {
        // By value or by reference: the argument outlives the call, a view of it is enough.
        return Variant::fromConstPtr(static_cast<const Bare*>(std::addressof(arg)));
    } else {
        return Variant::fromValue(arg);
    }
}

} // namespace cysigyr::detail
