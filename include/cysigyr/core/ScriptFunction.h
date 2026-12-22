// CySigyr - ScriptFunction.h
// Typed callable: ScriptFunction<R(Args...)> over a ScriptCallable, for C++ code that receives a script function
// (a reflected method parameter `ScriptFunction<void(f32)> onTick`) or hands a C++ function to a script.
//
//   ScriptFunction<bool(i32)> isEven = [](i32 v) { return v % 2 == 0; };   // C++ -> callable (one allocation)
//   cysokl::Result<bool> r = isEven(4);                                     // packs arguments on the stack
//
// operator() never allocates for its arguments: they are packed into Variants on the stack (strings as views,
// boxed `const T&` as pointer views, valid for the duration of the call). A `T&` hands over the caller's object, which
// the callee writes to. The result is converted with Variant::extract<R>().
//
// With CYSIGYR_ENABLED=0 the same class exists, header-only, as a plain C++ callable over std::function: code
// written against ScriptFunction keeps compiling and running without CySigyr.
//
// Hot-Reload: a ScriptFunction built from a C++ callable points at functions of the module that built it. It must
// be destroyed before that module (DLL / .so) is unloaded, like a HeapObject Variant.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Config.h"
#include "cysokl/types/Status.h"

#include <string_view>
#include <type_traits>
#include <utility>

#if CYSIGYR_ENABLED
#include "cysigyr/core/ArgBinding.h"
#include "cysigyr/core/ScriptCallable.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"

#include <array>
#include <new>
#else
#include <functional>
#endif

namespace cysigyr {

template <typename Signature>
class ScriptFunction;

#if CYSIGYR_ENABLED

namespace detail {

template <typename F>
struct CppCallableTarget {
    F fn;

    static cysokl::Result<Variant> call(void* target, cysokl::Span<const Variant> args) noexcept {
        try {
            return static_cast<CppCallableTarget*>(target)->fn(args);
        } catch (...) {
            return cysokl::Status(cysokl::ErrorCode::Internal, "C++ callable threw an exception");
        }
    }

    static void destroy(void* target) noexcept { delete static_cast<CppCallableTarget*>(target); }

    static constexpr ScriptCallableOps kOps{&call, &destroy, nullptr};
};

template <typename R, typename... Args>
struct CallableSignatureOf {
    static constexpr std::array<TypeId, sizeof...(Args)> kParams{TypeId::of<std::remove_cvref_t<Args>>()...};
    static constexpr CallableSignature kValue{TypeId::of<std::remove_cvref_t<R>>(),
                                              sizeof...(Args) == 0 ? nullptr : kParams.data(), sizeof...(Args)};
};

template <typename Sig>
struct IsScriptFunction<ScriptFunction<Sig>> : std::true_type {};

/// Static signature of a ScriptFunction parameter / return type, nullptr for any other type.
template <typename T>
[[nodiscard]] constexpr const CallableSignature* callableSignatureOf() noexcept {
    if constexpr (IsScriptFunction<std::remove_cvref_t<T>>::value) {
        return &std::remove_cvref_t<T>::signature();
    } else {
        return nullptr;
    }
}

} // namespace detail

/// Callable from a C++ function object `fn(cysokl::Span<const Variant>) -> cysokl::Result<Variant>` (untyped).
/// Allocates the target once. Exceptions thrown by `fn` become ErrorCode::Internal.
template <typename F>
[[nodiscard]] cysokl::Result<ScriptCallable> makeScriptCallable(F&& fn) noexcept {
    using Target = detail::CppCallableTarget<std::decay_t<F>>;
    Target* target = nullptr;
    try {
        target = new Target{std::forward<F>(fn)};
    } catch (...) {
        return cysokl::Status(cysokl::ErrorCode::OutOfMemory, "ScriptCallable target allocation failed");
    }
    return ScriptCallable::create(Target::kOps, target);
}

template <typename R, typename... Args>
class ScriptFunction<R(Args...)> {
    static_assert(!std::is_reference_v<R>, "ScriptFunction: a reference return type is not supported");
    static_assert(!std::is_same_v<std::remove_cv_t<R>, std::string_view>,
                  "ScriptFunction: a std::string_view return would point into the result of the call, destroyed "
                  "before the caller reads it: return std::string or cysokl::String");

public:
    using ReturnType = R;
    static constexpr usize kArity = sizeof...(Args);

    ScriptFunction() noexcept = default;
    explicit ScriptFunction(ScriptCallable callable) noexcept : callable_(std::move(callable)) {}

    /// Wraps a C++ function object invocable as R(Args...). Empty (calls return InvalidArgument) if the single
    /// allocation fails; use fromCpp to get the error.
    template <typename F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, ScriptFunction> &&
                 !std::is_same_v<std::remove_cvref_t<F>, ScriptCallable> && std::is_invocable_r_v<R, F&, Args...>)
    ScriptFunction(F&& fn) noexcept {
        auto made = fromCpp(std::forward<F>(fn));
        if (made.ok()) {
            callable_ = std::move(made).value().callable_;
        }
    }

    template <typename F>
        requires std::is_invocable_r_v<R, F&, Args...>
    [[nodiscard]] static cysokl::Result<ScriptFunction> fromCpp(F&& fn) noexcept {
        auto callable = makeScriptCallable(
            [f = std::forward<F>(fn)](cysokl::Span<const Variant> args) mutable -> cysokl::Result<Variant> {
                if (args.size() != kArity) {
                    return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "ScriptFunction: wrong argument count");
                }
                detail::BoundArgs<Args...> bound;
                CY_TRY(bound.bind(args));
                if constexpr (std::is_void_v<R>) {
                    bound.apply(f);
                    return Variant::makeVoid();
                } else {
                    return Variant::fromValue(static_cast<R>(bound.apply(f)));
                }
            });
        if (callable.failed()) {
            return callable.status();
        }
        return ScriptFunction(std::move(callable).value());
    }

    /// Calls the function. InvalidArgument when empty, InvalidState when its script is gone.
    cysokl::Result<R> operator()(Args... args) const noexcept {
        const std::array<Variant, kArity> argv{detail::argToVariant<Args>(args)...};
        auto result = callable_.call(cysokl::Span<const Variant>(argv.data(), argv.size()));
        if (result.failed()) {
            return result.status();
        }
        if constexpr (std::is_void_v<R>) {
            return cysokl::Result<void>{};
        } else {
            return result.value().template extract<R>();
        }
    }

    [[nodiscard]] const ScriptCallable& callable() const noexcept { return callable_; }
    [[nodiscard]] bool isValid() const noexcept { return callable_.isValid(); }
    [[nodiscard]] explicit operator bool() const noexcept { return !callable_.isNull(); }

    [[nodiscard]] static constexpr const CallableSignature& signature() noexcept {
        return detail::CallableSignatureOf<R, Args...>::kValue;
    }

    friend bool operator==(const ScriptFunction& a, const ScriptFunction& b) noexcept {
        return a.callable_ == b.callable_;
    }

private:
    ScriptCallable callable_;
};

/// Every ScriptFunction is a cysigyr.Callable value; its signature is in ParamMeta::callable.
template <typename Sig>
struct TypeNameTrait<ScriptFunction<Sig>> {
    static constexpr bool kDefined = true;
    static constexpr std::string_view name{"cysigyr.Callable"};
};

#else // CYSIGYR_ENABLED == 0

/// Reflection compiled out: a plain C++ callable with the same call syntax (header-only, no CySigyr runtime).
template <typename R, typename... Args>
class ScriptFunction<R(Args...)> {
    static_assert(!std::is_reference_v<R>, "ScriptFunction: a reference return type is not supported");
    static_assert(!std::is_same_v<std::remove_cv_t<R>, std::string_view>,
                  "ScriptFunction: a std::string_view return would point into the result of the call, destroyed "
                  "before the caller reads it: return std::string or cysokl::String");

public:
    using ReturnType = R;
    static constexpr std::size_t kArity = sizeof...(Args);

    ScriptFunction() noexcept = default;

    template <typename F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, ScriptFunction> && std::is_invocable_r_v<R, F&, Args...>)
    ScriptFunction(F&& fn) : fn_(std::forward<F>(fn)) {}

    cysokl::Result<R> operator()(Args... args) const {
        if (!fn_) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Empty ScriptFunction");
        }
        if constexpr (std::is_void_v<R>) {
            fn_(std::forward<Args>(args)...);
            return cysokl::Result<void>{};
        } else {
            return fn_(std::forward<Args>(args)...);
        }
    }

    [[nodiscard]] bool isValid() const noexcept { return static_cast<bool>(fn_); }
    [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(fn_); }

private:
    std::function<R(Args...)> fn_;
};

#endif // CYSIGYR_ENABLED

} // namespace cysigyr
