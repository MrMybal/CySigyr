// CySigyr - SignalMeta.h
// Zero-allocation typed C++ Signal<Args...> and runtime SignalMeta for C++ & script connections.
// Stripped when CYSIGYR_WITH_SCRIPT_BINDINGS == 0 (Signal<Args...> stays usable in C++).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Config.h"
#include "cysigyr/core/AnyView.h"
#include "cysigyr/core/ArgBinding.h"
#include "cysigyr/core/Attributes.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysigyr/core/Version.h"
#include "cysigyr/reflect/MethodMeta.h"
#include "cysokl/containers/SmallVector.h"
#include "cysokl/containers/Span.h"
#include "cysokl/types/Status.h"

#include <array>
#include <atomic>
#include <functional>
#include <string>
#include <utility>

namespace cysigyr {

using SignalConnectionId = u64;
inline constexpr SignalConnectionId kInvalidSignalConnection = 0;

using SignalRawCallback = void (*)(void* userData, cysokl::Span<const Variant> args) noexcept;
using SignalUserDataDeleter = void (*)(void* userData) noexcept;

namespace detail {

/// Process-wide unique connection ids. Defined out-of-line in CySigyr::Core so every DLL/.so shares ONE counter
/// (an inline function-local static would be duplicated per DLL on Windows and ids could collide on a Signal
/// connected from two modules, making disconnect(id) remove the wrong slot).
[[nodiscard]] CYSIGYR_API SignalConnectionId nextSignalConnectionId() noexcept;

struct SignalSlot {
    SignalConnectionId id = kInvalidSignalConnection;
    ModuleId ownerModule = kDefaultModuleId;
    SignalRawCallback callback = nullptr;
    void* userData = nullptr;
    SignalUserDataDeleter deleter = nullptr;

    void destroyUserData() noexcept {
        if (deleter != nullptr && userData != nullptr) {
            deleter(userData);
            userData = nullptr;
            deleter = nullptr;
        }
    }
};

} // namespace detail

/// Lightweight C++20 typed signal compatible with zero-alloc raw listeners, C++ lambdas,
/// and dynamic reflection / script bindings via SignalMeta.
///
/// Re-entrancy: callbacks may connect, disconnect (themselves or others), disconnectModule() or clear()
/// during an emission. Removal is deferred until the outermost emission returns, so a disconnected
/// listener is never invoked again and its userData is never destroyed while it can still be called.
/// Listeners connected during an emission are first invoked by the next emission.
/// Not allowed from inside a callback: destroying or move-assigning the Signal being emitted.
/// Signal<T&>: every listener receives the emitter's own object, in turn, with what the previous ones wrote there. A
/// raw listener receives a pointer to it (VariantKind::TypedPtr), valid during the emission only.
/// Not thread-safe: synchronize externally if a Signal is used from several threads.
template <typename... Args>
class Signal {
public:
    Signal() noexcept = default;

    Signal(const Signal&) = delete;
    Signal& operator=(const Signal&) = delete;

    Signal(Signal&& other) noexcept : slots_(std::move(other.slots_)), hasDeadSlots_(other.hasDeadSlots_) {
        other.slots_.clear();
        other.hasDeadSlots_ = false;
    }

    Signal& operator=(Signal&& other) noexcept {
        if (this != &other) {
            destroyAllSlots();
            slots_ = std::move(other.slots_);
            hasDeadSlots_ = other.hasDeadSlots_;
            other.slots_.clear();
            other.hasDeadSlots_ = false;
        }
        return *this;
    }

    ~Signal() noexcept { destroyAllSlots(); }

    /// Zero-allocation raw callback connection (preferred for scripts, C ABI, and hot paths).
    SignalConnectionId connectRaw(SignalRawCallback callback, void* userData = nullptr,
                                  ModuleId ownerModule = kDefaultModuleId,
                                  SignalUserDataDeleter deleter = nullptr) noexcept {
        if (callback == nullptr) {
            return kInvalidSignalConnection;
        }
        const SignalConnectionId id = detail::nextSignalConnectionId();
        slots_.push_back(detail::SignalSlot{id, ownerModule, callback, userData, deleter});
        return id;
    }

    /// Typed C++ callable connection (lambda / functor taking Args...).
    template <typename Fn>
        requires std::invocable<Fn&, Args...>
    SignalConnectionId connect(Fn&& fn, ModuleId ownerModule = kDefaultModuleId) {
        using Decayed = std::decay_t<Fn>;
        auto* heapFn = new Decayed(std::forward<Fn>(fn));
        auto invoke = [](void* ud, cysokl::Span<const Variant> rawArgs) noexcept {
            if (rawArgs.size() < sizeof...(Args)) {
                return;
            }
            detail::BoundArgs<Args...> bound;
            if (bound.bind(rawArgs).ok()) {
                bound.apply(*static_cast<Decayed*>(ud));
            }
        };
        auto destroy = [](void* ud) noexcept { delete static_cast<Decayed*>(ud); };
        return connectRaw(invoke, heapFn, ownerModule, destroy);
    }

    bool disconnect(SignalConnectionId id) noexcept {
        if (id == kInvalidSignalConnection) {
            return false;
        }
        for (detail::SignalSlot& slot : slots_) {
            if (slot.id == id && slot.callback != nullptr) {
                markDead(slot);
                purgeIfIdle();
                return true;
            }
        }
        return false;
    }

    usize disconnectModule(ModuleId moduleId) noexcept {
        usize removed = 0;
        for (detail::SignalSlot& slot : slots_) {
            if (slot.callback != nullptr && slot.ownerModule == moduleId) {
                markDead(slot);
                ++removed;
            }
        }
        purgeIfIdle();
        return removed;
    }

    void clear() noexcept {
        for (detail::SignalSlot& slot : slots_) {
            if (slot.callback != nullptr) {
                markDead(slot);
            }
        }
        purgeIfIdle();
    }

    /// Number of live listeners (listeners disconnected during an ongoing emission are not counted).
    [[nodiscard]] usize listenerCount() const noexcept {
        if (!hasDeadSlots_) {
            return slots_.size();
        }
        usize live = 0;
        for (const detail::SignalSlot& slot : slots_) {
            live += slot.callback != nullptr ? 1u : 0u;
        }
        return live;
    }

    /// Emits to all connected C++ and script listeners with zero heap allocation on the emit path.
    void emit(Args... args) const noexcept {
        if (slots_.empty()) {
            return;
        }
        if constexpr (sizeof...(Args) == 0) {
            emitDynamic({});
        } else {
            std::array<Variant, sizeof...(Args)> packed{packArg<Args>(args)...};
            emitDynamic(cysokl::Span<const Variant>(packed.data(), packed.size()));
        }
    }

    void operator()(Args... args) const noexcept { emit(std::forward<Args>(args)...); }

    /// Emits using dynamic Variants (used by scripts / C ABI / SignalMeta). Zero heap allocation, no snapshot:
    /// slots are never removed while emitting (deferred), so iterating by index over the initial count is safe
    /// even if callbacks connect new listeners (which may reallocate the slot storage).
    /// The arguments are not checked: a typed listener they do not convert for is skipped. SignalMeta::emit checks.
    void emitDynamic(cysokl::Span<const Variant> args) const noexcept {
        const usize count = slots_.size();
        if (count == 0) {
            return;
        }
        ++emitDepth_;
        for (usize i = 0; i < count; ++i) {
            // Re-read every iteration: an earlier callback may have disconnected this slot.
            const detail::SignalSlot& slot = slots_[i];
            const SignalRawCallback callback = slot.callback;
            if (callback != nullptr) {
                callback(slot.userData, args);
            }
        }
        --emitDepth_;
        purgeIfIdle();
    }

private:
    template <typename P>
    [[nodiscard]] static Variant packArg(std::remove_reference_t<P>& arg) noexcept {
        if constexpr (detail::kWritesToCaller<P>) {
            return detail::argToVariant<P>(arg);
        } else {
            return Variant::fromValue(arg);
        }
    }

    void markDead(detail::SignalSlot& slot) noexcept {
        slot.callback = nullptr;
        hasDeadSlots_ = true;
    }

    /// Destroys the userData of disconnected slots and compacts storage, only when no emission is running.
    void purgeIfIdle() const noexcept {
        if (emitDepth_ != 0 || !hasDeadSlots_) {
            return;
        }
        hasDeadSlots_ = false;
        for (usize i = 0; i < slots_.size();) {
            if (slots_[i].callback == nullptr) {
                // Remove first, then run the deleter, so a deleter touching this Signal sees a consistent state.
                detail::SignalSlot dead = slots_[i];
                slots_.erase(slots_.begin() + static_cast<isize>(i));
                dead.destroyUserData();
            } else {
                ++i;
            }
        }
    }

    void destroyAllSlots() noexcept {
        for (detail::SignalSlot& slot : slots_) {
            slot.destroyUserData();
        }
        slots_.clear();
        hasDeadSlots_ = false;
    }

    mutable cysokl::SmallVector<detail::SignalSlot, 4> slots_;
    mutable u32 emitDepth_ = 0;
    mutable bool hasDeadSlots_ = false;
};

#if CYSIGYR_WITH_SCRIPT_BINDINGS

struct SignalMeta {
    using ConnectFn = cysokl::Result<SignalConnectionId> (*)(AnyMutView instance, SignalRawCallback cb, void* userData,
                                                             ModuleId ownerModule,
                                                             SignalUserDataDeleter deleter) noexcept;
    using DisconnectFn = cysokl::Status (*)(AnyMutView instance, SignalConnectionId id) noexcept;
    using DisconnectModuleFn = usize (*)(AnyMutView instance, ModuleId moduleId) noexcept;
    using EmitFn = cysokl::Status (*)(AnyView instance, cysokl::Span<const Variant> args) noexcept;

    std::string name;
    u64 nameHash = 0; ///< XXH64 of `name` (filled by TypeRegistry::registerType) for integer-compare lookups.
    SignalId id{};
    TypeId ownerTypeId{};
    SignalFlags flags = SignalFlags::ScriptBindable;
    cysokl::SmallVector<ParamMeta, 8> params;
    ConnectFn connectFn = nullptr;
    DisconnectFn disconnectFn = nullptr;
    DisconnectModuleFn disconnectModuleFn = nullptr;
    EmitFn emitFn = nullptr;
    ScriptAttributeSet scriptAttributes{}; ///< Script-facing attributes (script.name, deprecated, ...).

    /// Disconnects every listener owned by `moduleId` on `instance` (Hot-Reload purge). Returns 0 on type mismatch.
    usize disconnectModule(AnyMutView instance, ModuleId moduleId) const noexcept {
        if (disconnectModuleFn == nullptr || !instance.isValid() ||
            (ownerTypeId.isValid() && instance.typeId() != ownerTypeId)) {
            return 0;
        }
        return disconnectModuleFn(instance, moduleId);
    }

#if CYSIGYR_WITH_EDITOR_META
    EditorMeta editor{};
    AttributeSet attributes{};
#endif

    [[nodiscard]] cysokl::Result<SignalConnectionId> connectRaw(AnyMutView instance, SignalRawCallback cb,
                                                                void* userData = nullptr,
                                                                ModuleId ownerModule = kDefaultModuleId,
                                                                SignalUserDataDeleter deleter = nullptr) const noexcept {
        if (connectFn == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::NotSupported, "Signal has no connect thunk");
        }
        if (!instance.isValid()) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Null instance for signal connect");
        }
        if (ownerTypeId.isValid() && instance.typeId() != ownerTypeId) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Instance type does not own this signal");
        }
        return connectFn(instance, cb, userData, ownerModule, deleter);
    }

    [[nodiscard]] cysokl::Status disconnect(AnyMutView instance, SignalConnectionId connectionId) const noexcept {
        if (disconnectFn == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::NotSupported, "Signal has no disconnect thunk");
        }
        if (!instance.isValid()) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Null instance for signal disconnect");
        }
        if (ownerTypeId.isValid() && instance.typeId() != ownerTypeId) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Instance type does not own this signal");
        }
        return disconnectFn(instance, connectionId);
    }

    /// Emits to every listener, or to none: fails when the number of arguments is not the signal's, or when one does
    /// not convert to its parameter's type (InvalidArgument, OutOfRange), whether or not there are listeners.
    [[nodiscard]] cysokl::Status emit(AnyView instance, cysokl::Span<const Variant> args = {}) const noexcept {
        if (emitFn == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::NotSupported, "Signal has no emit thunk");
        }
        if (!instance.isValid()) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Null instance for signal emit");
        }
        if (ownerTypeId.isValid() && instance.typeId() != ownerTypeId) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Instance type does not own this signal");
        }
        if (args.size() != params.size()) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Signal argument count mismatch");
        }
        return emitFn(instance, args);
    }
};

#endif // CYSIGYR_WITH_SCRIPT_BINDINGS

} // namespace cysigyr
