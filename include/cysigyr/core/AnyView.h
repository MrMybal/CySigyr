// CySigyr - AnyView.h
// Non-owning, zero-copy, zero-allocation typed references (AnyView / AnyMutView).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"

#include <memory>
#include <type_traits>

namespace cysigyr {

/// Non-owning read-only typed pointer (16 bytes, trivially copyable, zero copy).
class AnyView {
public:
    constexpr AnyView() noexcept = default;

    template <typename T>
        requires(!std::is_same_v<std::remove_cvref_t<T>, AnyView> && !std::is_pointer_v<std::remove_cvref_t<T>> &&
                 HasCanonicalTypeName<std::remove_cvref_t<T>>)
    [[nodiscard]] static AnyView from(const T& object) noexcept {
        return AnyView(std::addressof(object), TypeId::of<std::remove_cvref_t<T>>());
    }

    [[nodiscard]] static constexpr AnyView fromRaw(const void* data, TypeId typeId) noexcept {
        return AnyView(data, typeId);
    }

    [[nodiscard]] constexpr bool isValid() const noexcept { return data_ != nullptr && typeId_.isValid(); }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return isValid(); }
    [[nodiscard]] constexpr TypeId typeId() const noexcept { return typeId_; }
    [[nodiscard]] constexpr const void* rawPtr() const noexcept { return data_; }

    template <typename T>
    [[nodiscard]] constexpr bool is() const noexcept {
        return isValid() && typeId_ == TypeId::of<std::remove_cvref_t<T>>();
    }

    template <typename T>
    [[nodiscard]] const T* tryAs() const noexcept {
        if (!is<T>()) {
            return nullptr;
        }
        return static_cast<const T*>(data_);
    }

    friend constexpr bool operator==(const AnyView&, const AnyView&) noexcept = default;

private:
    constexpr AnyView(const void* data, TypeId typeId) noexcept : data_(data), typeId_(typeId) {}

    const void* data_ = nullptr;
    TypeId typeId_{};
};

static_assert(sizeof(AnyView) == 16 && std::is_trivially_copyable_v<AnyView>);

/// Non-owning mutable typed pointer (16 bytes, trivially copyable, zero copy).
class AnyMutView {
public:
    constexpr AnyMutView() noexcept = default;

    template <typename T>
        requires(!std::is_const_v<T> && !std::is_same_v<std::remove_cvref_t<T>, AnyMutView> &&
                 !std::is_same_v<std::remove_cvref_t<T>, AnyView> && !std::is_pointer_v<std::remove_cvref_t<T>> &&
                 HasCanonicalTypeName<std::remove_cvref_t<T>>)
    [[nodiscard]] static AnyMutView from(T& object) noexcept {
        return AnyMutView(std::addressof(object), TypeId::of<std::remove_cvref_t<T>>());
    }

    [[nodiscard]] static constexpr AnyMutView fromRaw(void* data, TypeId typeId) noexcept {
        return AnyMutView(data, typeId);
    }

    [[nodiscard]] constexpr bool isValid() const noexcept { return data_ != nullptr && typeId_.isValid(); }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return isValid(); }
    [[nodiscard]] constexpr TypeId typeId() const noexcept { return typeId_; }
    [[nodiscard]] constexpr void* rawPtr() const noexcept { return data_; }

    [[nodiscard]] constexpr AnyView asConst() const noexcept { return AnyView::fromRaw(data_, typeId_); }
    constexpr operator AnyView() const noexcept { return asConst(); }

    template <typename T>
    [[nodiscard]] constexpr bool is() const noexcept {
        return isValid() && typeId_ == TypeId::of<std::remove_cvref_t<T>>();
    }

    template <typename T>
    [[nodiscard]] T* tryAs() const noexcept {
        if (!is<T>()) {
            return nullptr;
        }
        return static_cast<T*>(data_);
    }

    friend constexpr bool operator==(const AnyMutView&, const AnyMutView&) noexcept = default;

private:
    constexpr AnyMutView(void* data, TypeId typeId) noexcept : data_(data), typeId_(typeId) {}

    void* data_ = nullptr;
    TypeId typeId_{};
};

static_assert(sizeof(AnyMutView) == 16 && std::is_trivially_copyable_v<AnyMutView>);

} // namespace cysigyr
