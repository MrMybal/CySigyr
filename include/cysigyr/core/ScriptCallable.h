// CySigyr - ScriptCallable.h
// Language-agnostic first-class function value: a script closure handed to C++ (event callback, predicate,
// coroutine continuation), or a C++ function handed to a script. Stored in a Variant (VariantKind::Callable).
//
// A ScriptCallable is a pointer-sized handle to a reference-counted block {refs, valid, ops, target}, allocated
// once when the callable is created. Copying a handle (and the Variant that holds it) is an atomic increment:
// no allocation. The runtime that created the callable supplies its ScriptCallableOps and invalidates the
// callable when the target dies (script unloaded, hot-reloaded, runtime shut down): later calls return
// InvalidState instead of reaching freed VM state. invalidate() does not wait for a call in flight: a runtime's
// `call` must tolerate racing with its own teardown (check its own liveness under its own lock).
//
// Calls run under the limits of the execution context of the module that created the callable, whoever calls it.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"
#include "cysigyr/core/Version.h"
#include "cysokl/containers/Span.h"
#include "cysokl/types/Status.h"

#include <atomic>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cysigyr {

class Variant;

/// Behaviour of a callable, supplied by its creator (a script runtime, or C++ through makeScriptCallable).
/// Must outlive every callable created with it: static storage in practice. Every function is noexcept.
struct ScriptCallableOps {
    /// Required. Calls the target. Never called after invalidate() returned, except by a call that had already
    /// passed the validity check (see above).
    cysokl::Result<Variant> (*call)(void* target, cysokl::Span<const Variant> args) noexcept = nullptr;
    /// Optional. Releases the target when the last handle goes away (after invalidate(), or never invalidated).
    void (*destroy)(void* target) noexcept = nullptr;
    /// Optional. Short human-readable description ("luau function onHit (game/ai.luau:42)").
    std::string_view (*describe)(const void* target) noexcept = nullptr;
};

/// Static signature of a typed callable parameter (ScriptFunction<R(Args...)>), exported in the schema.
struct CallableSignature {
    TypeId returnTypeId{};
    const TypeId* paramTypeIds = nullptr;
    usize paramCount = 0;

    [[nodiscard]] cysokl::Span<const TypeId> params() const noexcept {
        return cysokl::Span<const TypeId>(paramTypeIds, paramCount);
    }
};

namespace detail {

struct ScriptCallableBlock {
    std::atomic<u32> refs{1};
    std::atomic<u32> valid{1};
    const ScriptCallableOps* ops = nullptr;
    void* target = nullptr;
};

[[nodiscard]] CYSIGYR_API ScriptCallableBlock* createScriptCallableBlock(const ScriptCallableOps* ops,
                                                                         void* target) noexcept;
CYSIGYR_API void destroyScriptCallableBlock(ScriptCallableBlock* block) noexcept;

/// True for ScriptFunction<Sig> (specialized in ScriptFunction.h).
template <typename T>
struct IsScriptFunction : std::false_type {};

} // namespace detail

class ScriptCallable {
public:
    constexpr ScriptCallable() noexcept = default;
    constexpr ScriptCallable(std::nullptr_t) noexcept {}

    ScriptCallable(const ScriptCallable& other) noexcept : block_(other.block_) { retain(); }
    ScriptCallable(ScriptCallable&& other) noexcept : block_(std::exchange(other.block_, nullptr)) {}

    ScriptCallable& operator=(const ScriptCallable& other) noexcept {
        if (block_ != other.block_) {
            other.retain();
            release();
            block_ = other.block_;
        }
        return *this;
    }

    ScriptCallable& operator=(ScriptCallable&& other) noexcept {
        if (this != &other) {
            release();
            block_ = std::exchange(other.block_, nullptr);
        }
        return *this;
    }

    ~ScriptCallable() { release(); }

    /// Creates a callable over `target`. `ops` must have static storage duration and a non-null `call`. On
    /// failure (out of memory, null call) `ops.destroy(target)` is invoked and the error returned.
    [[nodiscard]] CYSIGYR_API static cysokl::Result<ScriptCallable> create(const ScriptCallableOps& ops,
                                                                          void* target) noexcept;

    /// Calls the target. InvalidState when invalidated, InvalidArgument when null. Defined in Variant.h.
    [[nodiscard]] cysokl::Result<Variant> call(cysokl::Span<const Variant> args) const noexcept;

    /// Makes every handle of this callable refuse further calls (InvalidState). Idempotent, thread-safe, does
    /// not wait for a call in flight. Called by the creating runtime when the target dies.
    void invalidate() const noexcept {
        if (block_ != nullptr) {
            block_->valid.store(0, std::memory_order_release);
        }
    }

    /// Non-null and not invalidated.
    [[nodiscard]] bool isValid() const noexcept {
        return block_ != nullptr && block_->valid.load(std::memory_order_acquire) != 0;
    }

    [[nodiscard]] constexpr bool isNull() const noexcept { return block_ == nullptr; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return block_ != nullptr; }

    /// The creator's ops and target: lets a runtime recognize its own callables when they come back (unwrap a
    /// Luau function instead of calling it through C++).
    [[nodiscard]] const ScriptCallableOps* ops() const noexcept { return block_ != nullptr ? block_->ops : nullptr; }
    [[nodiscard]] void* target() const noexcept { return block_ != nullptr ? block_->target : nullptr; }

    [[nodiscard]] std::string_view describe() const noexcept {
        if (block_ == nullptr || block_->ops == nullptr || block_->ops->describe == nullptr) {
            return {};
        }
        return block_->ops->describe(block_->target);
    }

    /// Number of live handles (diagnostics and tests).
    [[nodiscard]] u32 useCount() const noexcept {
        return block_ != nullptr ? block_->refs.load(std::memory_order_relaxed) : 0;
    }

    /// Identity: two handles are equal when they share the same block.
    friend bool operator==(const ScriptCallable& a, const ScriptCallable& b) noexcept { return a.block_ == b.block_; }

    /// Raw block, for the C ABI (cysigyr_callable_t*). adopt() takes over one reference, borrow() adds one.
    [[nodiscard]] detail::ScriptCallableBlock* rawBlock() const noexcept { return block_; }
    [[nodiscard]] static ScriptCallable adopt(detail::ScriptCallableBlock* block) noexcept {
        ScriptCallable c;
        c.block_ = block;
        return c;
    }
    [[nodiscard]] static ScriptCallable borrow(detail::ScriptCallableBlock* block) noexcept {
        ScriptCallable c;
        c.block_ = block;
        c.retain();
        return c;
    }
    /// Gives up the handle's reference without releasing it (C ABI out values).
    [[nodiscard]] detail::ScriptCallableBlock* detach() noexcept { return std::exchange(block_, nullptr); }

private:
    void retain() const noexcept {
        if (block_ != nullptr) {
            block_->refs.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void release() noexcept {
        if (block_ != nullptr && block_->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            detail::destroyScriptCallableBlock(block_);
        }
        block_ = nullptr;
    }

    detail::ScriptCallableBlock* block_ = nullptr;
};

static_assert(sizeof(ScriptCallable) == sizeof(void*), "ScriptCallable is a pointer-sized handle");

} // namespace cysigyr

CYSIGYR_DECLARE_TYPE_NAME(cysigyr::ScriptCallable, "cysigyr.Callable");
