// CySigyr - TypeRegistry.h
// Thread-safe per-process TypeRegistry with ModuleId ownership and Hot-Reload safe unregistration.
//
// Metadata lifetime:
//   - Metadata is stored in shared_ptr<const TypeMeta/EnumMeta>. Every dispatch entry point (getField, setField,
//     invoke, connectSignal, emitSignal, ...) and every *LookupResult keeps the declaring TypeMeta alive for the
//     duration of the call / lifetime of the result, so a concurrent unregisterModule() can never free metadata
//     that is still in use.
//   - Raw-pointer lookups (findType, findEnum, allTypesSorted, ...) stay valid only until the type is
//     unregistered. Use findTypeShared / findEnumShared / typesSnapshotSorted when another thread may unregister.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Config.h"
#include "cysigyr/core/AbiGuard.h"
#include "cysigyr/core/AnyView.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysigyr/core/Version.h"
#include "cysigyr/reflect/EnumMeta.h"
#include "cysigyr/reflect/TypeMeta.h"
#include "cysokl/containers/Span.h"
#include "cysokl/types/Status.h"

#include <atomic>
#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cysigyr {

namespace detail {
/// Per-type flattened member index (own + inherited fields/methods/signals with their base offsets),
/// built lazily on first lookup and dropped whenever the set of registered types changes.
struct FlatMemberIndex;
} // namespace detail

/// Listener notified when metadata is removed from a TypeRegistry (used by ScriptHost to invalidate caches).
/// Callbacks run outside the registry lock while the removed metadata is still alive.
class IModuleLifecycleListener {
public:
    virtual ~IModuleLifecycleListener() = default;

    /// Every type/enum owned by `moduleId` was removed (unregisterModule, or clear()).
    virtual void onModuleUnregistered(ModuleId moduleId) noexcept = 0;

    /// A single type or enum owned by `ownerModule` was removed (unregisterType / unregisterEnum, e.g. by a
    /// CYSIGYR_REFLECT static registrar when its DLL unloads). Default: conservatively invalidate the module.
    virtual void onTypeUnregistered(TypeId typeId, ModuleId ownerModule) noexcept {
        CY_UNUSED(typeId);
        onModuleUnregistered(ownerModule);
    }
};

struct FieldLookupResult {
    const FieldMeta* field = nullptr;
    isize baseOffset = 0;
    TypeId declaringTypeId{};
    std::shared_ptr<const TypeMeta> declaringType; ///< Keeps `field` alive even if the type is unregistered.

    [[nodiscard]] explicit operator bool() const noexcept { return field != nullptr; }
};

#if CYSIGYR_WITH_SCRIPT_BINDINGS
struct MethodLookupResult {
    const MethodMeta* method = nullptr;
    isize baseOffset = 0;
    TypeId declaringTypeId{};
    std::shared_ptr<const TypeMeta> declaringType; ///< Keeps `method` alive even if the type is unregistered.

    [[nodiscard]] explicit operator bool() const noexcept { return method != nullptr; }
};

struct SignalLookupResult {
    const SignalMeta* signal = nullptr;
    isize baseOffset = 0;
    TypeId declaringTypeId{};
    std::shared_ptr<const TypeMeta> declaringType; ///< Keeps `signal` alive even if the type is unregistered.

    [[nodiscard]] explicit operator bool() const noexcept { return signal != nullptr; }
};
#endif

/// Thread-safe reflection registry (one shared global() instance per process, or isolated local instances).
///
/// Inheritance-aware lookups (findFieldRecursive, getField, invoke, castToBase, ...) resolve through a cached,
/// flattened per-type index: one hash probe regardless of hierarchy depth or member count. The cache is built
/// on the first lookup of a type and invalidated by any type registration / unregistration.
class TypeRegistry {
public:
    TypeRegistry() = default;
    ~TypeRegistry() = default;

    CY_NON_COPYABLE_NON_MOVABLE(TypeRegistry);

    /// Single process-wide TypeRegistry (shared across DLLs when built with CYSIGYR_BUILD_SHARED=ON).
    [[nodiscard]] CYSIGYR_API static TypeRegistry& global() noexcept;

    /// Returns true while global() has not been torn down at process exit.
    [[nodiscard]] CYSIGYR_API static bool isGlobalAlive() noexcept;

    // --- Registration & Hot-Reload lifecycle ---------------------------------------------------
    [[nodiscard]] CYSIGYR_API cysokl::Status registerType(TypeMeta meta);
    [[nodiscard]] CYSIGYR_API cysokl::Status registerEnum(EnumMeta meta);

    /// Removes a type/enum regardless of its owner and notifies listeners.
    CYSIGYR_API bool unregisterType(TypeId id);
    CYSIGYR_API bool unregisterEnum(TypeId id);

    /// Removes a type/enum only if it is currently owned by `ownerModule` (Hot-Reload safe: a module never
    /// removes a type re-registered by another module or by a newer version of itself).
    CYSIGYR_API bool unregisterType(TypeId id, ModuleId ownerModule);
    CYSIGYR_API bool unregisterEnum(TypeId id, ModuleId ownerModule);

    /// Atomically removes every TypeMeta and EnumMeta owned by `moduleId` and notifies listeners.
    /// Returns total number of types + enums removed.
    CYSIGYR_API usize unregisterModule(ModuleId moduleId);

    CYSIGYR_API void addModuleListener(IModuleLifecycleListener* listener);
    CYSIGYR_API void removeModuleListener(IModuleLifecycleListener* listener);

    /// Removes everything and notifies listeners once per affected module.
    CYSIGYR_API void clear();

    /// Failed CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM static registrations ("name: reason"), e.g. a duplicate
    /// canonical name registered by two modules. Static registration runs before main() and cannot report errors.
    [[nodiscard]] CYSIGYR_API std::vector<std::string> staticRegistrationFailures() const;
    CYSIGYR_API void recordStaticRegistrationFailure(std::string_view canonicalName, const cysokl::Status& status);

    // --- Lookups -------------------------------------------------------------------------------
    /// Raw pointer: valid until the type is unregistered (see findTypeShared for concurrent unregistration).
    [[nodiscard]] CYSIGYR_API const TypeMeta* findType(TypeId id) const noexcept;
    [[nodiscard]] CYSIGYR_API const TypeMeta* findType(std::string_view canonicalName) const noexcept;
    [[nodiscard]] CYSIGYR_API std::shared_ptr<const TypeMeta> findTypeShared(TypeId id) const noexcept;

    template <typename T>
    [[nodiscard]] const TypeMeta* findType() const noexcept {
        return findType(TypeId::of<std::remove_cvref_t<T>>());
    }

    [[nodiscard]] CYSIGYR_API const EnumMeta* findEnum(TypeId id) const noexcept;
    [[nodiscard]] CYSIGYR_API const EnumMeta* findEnum(std::string_view canonicalName) const noexcept;
    [[nodiscard]] CYSIGYR_API std::shared_ptr<const EnumMeta> findEnumShared(TypeId id) const noexcept;

    template <typename E>
    [[nodiscard]] const EnumMeta* findEnum() const noexcept {
        return findEnum(TypeId::of<std::remove_cvref_t<E>>());
    }

    [[nodiscard]] CYSIGYR_API usize typeCount() const noexcept;
    [[nodiscard]] CYSIGYR_API usize enumCount() const noexcept;

    /// Changes on every modification of the registered set (type/enum registration, unregistration, clear).
    /// Values are unique process-wide (never reused, even by another registry); 0 means "never modified".
    /// Equal non-zero values mean identical contents, so derived data (exported schema, caches) can be reused.
    [[nodiscard]] CYSIGYR_API u64 generation() const noexcept;

    /// Returns raw pointers sorted deterministically by canonicalName (valid until unregistration).
    [[nodiscard]] CYSIGYR_API std::vector<const TypeMeta*> allTypesSorted() const;
    [[nodiscard]] CYSIGYR_API std::vector<const EnumMeta*> allEnumsSorted() const;

    /// Same ordering, but the snapshot keeps every entry alive (safe against concurrent unregistration).
    [[nodiscard]] CYSIGYR_API std::vector<std::shared_ptr<const TypeMeta>> typesSnapshotSorted() const;
    [[nodiscard]] CYSIGYR_API std::vector<std::shared_ptr<const EnumMeta>> enumsSnapshotSorted() const;

    // --- Inheritance & casting -----------------------------------------------------------------
    [[nodiscard]] CYSIGYR_API bool isDerivedFrom(TypeId derived, TypeId base) const noexcept;
    [[nodiscard]] CYSIGYR_API bool computeBaseOffset(TypeId derived, TypeId base, isize& outOffset) const noexcept;

    [[nodiscard]] CYSIGYR_API AnyView castToBase(AnyView instance, TypeId baseTypeId) const noexcept;
    [[nodiscard]] CYSIGYR_API AnyMutView castToBase(AnyMutView instance, TypeId baseTypeId) const noexcept;

    // --- Field access (inheritance-aware) ------------------------------------------------------
    [[nodiscard]] CYSIGYR_API FieldLookupResult findFieldRecursive(TypeId typeId,
                                                                   std::string_view fieldName) const noexcept;
    [[nodiscard]] CYSIGYR_API FieldLookupResult findFieldByIdRecursive(TypeId typeId, FieldId fieldId) const noexcept;

    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> getField(AnyView instance,
                                                               std::string_view fieldName) const noexcept;
    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> getField(AnyView instance, FieldId fieldId) const noexcept;
    [[nodiscard]] CYSIGYR_API cysokl::Status setField(AnyMutView instance, std::string_view fieldName,
                                                      const Variant& value) const noexcept;
    [[nodiscard]] CYSIGYR_API cysokl::Status setField(AnyMutView instance, FieldId fieldId,
                                                      const Variant& value) const noexcept;

    // --- Method & signal dispatch (inheritance-aware, stripped if SCRIPT_BINDINGS=0) -----------
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    [[nodiscard]] CYSIGYR_API MethodLookupResult findMethodRecursive(TypeId typeId,
                                                                     std::string_view methodName) const noexcept;
    [[nodiscard]] CYSIGYR_API MethodLookupResult findMethodByIdRecursive(TypeId typeId,
                                                                         MethodId methodId) const noexcept;
    [[nodiscard]] CYSIGYR_API SignalLookupResult findSignalRecursive(TypeId typeId,
                                                                     std::string_view signalName) const noexcept;

    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> invoke(AnyMutView instance, std::string_view methodName,
                                                             cysokl::Span<const Variant> args = {}) const noexcept;
    /// Fast path for script runtimes that cache MethodIds (no string hashing).
    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> invoke(AnyMutView instance, MethodId methodId,
                                                             cysokl::Span<const Variant> args = {}) const noexcept;
    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> invokeConst(AnyView instance, std::string_view methodName,
                                                                  cysokl::Span<const Variant> args = {}) const noexcept;
    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> invokeConst(AnyView instance, MethodId methodId,
                                                                  cysokl::Span<const Variant> args = {}) const noexcept;
    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> invokeStatic(
        TypeId typeId, std::string_view methodName, cysokl::Span<const Variant> args = {}) const noexcept;

    [[nodiscard]] CYSIGYR_API cysokl::Result<SignalConnectionId> connectSignal(
        AnyMutView instance, std::string_view signalName, SignalRawCallback callback, void* userData = nullptr,
        ModuleId ownerModule = kDefaultModuleId, SignalUserDataDeleter deleter = nullptr) const noexcept;

    [[nodiscard]] CYSIGYR_API cysokl::Status disconnectSignal(AnyMutView instance, std::string_view signalName,
                                                              SignalConnectionId connectionId) const noexcept;

    [[nodiscard]] CYSIGYR_API cysokl::Status emitSignal(AnyView instance, std::string_view signalName,
                                                        cysokl::Span<const Variant> args = {}) const noexcept;
#endif

private:
    bool removeOne(TypeId id, bool isEnum, bool checkOwner, ModuleId ownerModule);

    /// Runs `fn(const detail::FlatMemberIndex*)` under the registry lock (nullptr: type not registered, or the
    /// index could not be built). Builds and caches the index on a miss. Defined in TypeRegistry.cpp only.
    template <typename Fn>
    auto withFlatIndex(TypeId typeId, Fn&& fn) const noexcept;

    mutable std::shared_mutex mutex_;
    std::atomic<u64> generation_{0}; ///< Set to a fresh unique value under the exclusive lock on every change.
    std::unordered_map<TypeId, std::shared_ptr<const TypeMeta>> types_;
    /// Lazily built flattened indexes. Written only under the exclusive lock; cleared on every type change.
    mutable std::unordered_map<TypeId, std::shared_ptr<const detail::FlatMemberIndex>> flatIndex_;
    std::unordered_map<TypeId, std::shared_ptr<const EnumMeta>> enums_;
    std::vector<IModuleLifecycleListener*> listeners_;
    std::vector<std::string> staticRegistrationFailures_;
};

} // namespace cysigyr
