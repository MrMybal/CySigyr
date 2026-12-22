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
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cysigyr {

class TypeRegistry;

namespace detail {
/// Per-type flattened member index (own + inherited fields/methods/signals with their base offsets),
/// built lazily on first lookup and dropped whenever the set of registered types changes.
struct FlatMemberIndex;

/// What one part of the registry's lock keeps of the flattened indexes (TypeRegistry.cpp).
struct ShardIndexes;

/// One part of the registry's lock. A reader takes one part, always the same for a given thread; a writer takes
/// them all. Threads that only read therefore write to different cache lines.
struct RegistryLockShard {
    std::shared_mutex mutex;
    std::shared_ptr<ShardIndexes> indexes; ///< Guarded by `mutex`. Made on the part's first lookup.
    byte padding[128 - (sizeof(std::shared_mutex) + sizeof(std::shared_ptr<ShardIndexes>)) % 128];
};

/// One CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM declaration. The static object the macro makes is a link of a
/// process-wide list: making it allocates nothing and touches no registry, so it is harmless before main() and
/// leaves nothing behind after it. The description itself is built when a registry asks for it
/// (TypeRegistry::registerStaticDeclarations), or at once when a global registry is already installed (a module
/// loaded while the host runs).
struct StaticDeclaration {
    using ApplyFn = cysokl::Status (*)(StaticDeclaration& self, TypeRegistry& registry);

    ApplyFn apply = nullptr;        ///< Builds the description and registers it in `registry`.
    std::string_view canonicalName; ///< Static storage: the literal given to the macro.
    ModuleId moduleId{};
    TypeId typeId{};
    bool isEnum = false;
    TypeRegistry* registeredIn = nullptr; ///< The registry that holds the description, if one does.
    /// The registry that refused it (the failure is recorded there). It registers it as soon as the type that
    /// holds the name is removed.
    TypeRegistry* refusedBy = nullptr;
    StaticDeclaration* next = nullptr;
    StaticDeclaration* previous = nullptr;
};

/// Adds the declaration to the list and, when a global registry is installed, registers it there.
CYSIGYR_API void linkStaticDeclaration(StaticDeclaration& declaration) noexcept;
/// Takes the description out of the registry that holds it (a declaration refused because of it takes over: the
/// newer version of a module, loaded before the old one goes), and the declaration out of the list.
CYSIGYR_API void unlinkStaticDeclaration(StaticDeclaration& declaration) noexcept;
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
///
/// Lookups and dispatch from several threads do not slow each other down (as long as there are not many more
/// threads than parts of the lock); a registration or an unregistration waits for all of them.
class TypeRegistry {
public:
    TypeRegistry() = default;
    /// Uninstalls itself if it is the global registry, and lets go of the static declarations it holds or
    /// refused (they become registrable again in the next registry).
    CYSIGYR_API ~TypeRegistry();

    CY_NON_COPYABLE_NON_MOVABLE(TypeRegistry);

    // --- Process-wide (global) registry --------------------------------------------------------------
    /// The installed process-wide registry (shared across DLLs when built with CYSIGYR_BUILD_SHARED=ON).
    /// The library never creates one: the host makes a registry, installs it (installGlobal or
    /// GlobalRegistryScope) and destroys it when it stops, so nothing is allocated before main() and nothing is
    /// left after it. Calling this while none is installed is a programming error: it panics (CY_PANIC).
    [[nodiscard]] CYSIGYR_API static TypeRegistry& global() noexcept;

    /// The installed registry, or nullptr when none is.
    [[nodiscard]] CYSIGYR_API static TypeRegistry* installedGlobal() noexcept;

    /// True while a global registry is installed.
    [[nodiscard]] CYSIGYR_API static bool isGlobalAlive() noexcept;

    /// Makes `registry` the one global() returns; nullptr uninstalls. A registry also uninstalls itself when it
    /// is destroyed. Not while other threads use global().
    CYSIGYR_API static void installGlobal(TypeRegistry* registry) noexcept;

    // --- Static declarations (CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM) --------------------------------
    /// Registers here every static declaration of the process that no registry holds yet (and that this
    /// registry has not refused), sorted by canonical name then module id: the result never depends on the
    /// static-initialization (link) order. Returns how many were registered; refusals (e.g. one name declared by
    /// two modules: the lower module id wins) are listed by staticRegistrationFailures(). A declaration
    /// constructed while a global registry is installed (module loaded at run time) registers there at once.
    /// Not concurrently with the unloading of a module that holds declarations.
    CYSIGYR_API usize registerStaticDeclarations();

    /// The fields that an id does not reach through a derived type, one line each, sorted by type name: a derived
    /// type numbers one of its fields like a field of another name in a base, or two of its bases do, and the lookup
    /// by id finds the first (own fields, then each base in order). Names are not affected. Two fields of one name
    /// are left out: a derived member hides the base's, as in C++. The registration accepts such a type, since the
    /// base may be another author's: call this once everything is registered (tools, tests, start of a debug build).
    [[nodiscard]] CYSIGYR_API std::vector<std::string> fieldIdCollisions() const;

    /// How many static declarations the process has, registered or not.
    [[nodiscard]] CYSIGYR_API static usize staticDeclarationCount() noexcept;

    // --- Registration & Hot-Reload lifecycle ---------------------------------------------------
    /// InvalidArgument, with a message that names the type and the member, when two fields share a name or a
    /// FieldId, or two methods (overloads included) or two signals share a name: a lookup would only ever find the
    /// first. AlreadyExists when the name is taken.
    [[nodiscard]] CYSIGYR_API cysokl::Status registerType(TypeMeta meta);
    /// Same, for two values of one name (two names for one value are fine).
    [[nodiscard]] CYSIGYR_API cysokl::Status registerEnum(EnumMeta meta);

    // Each removal ends, once the listeners have been told, by registering the static declarations that were
    // refused because of what it removed: the newer version of a module, loaded before the old one goes, or
    // another module that declares the same container type, takes over. Of several candidates the lower module id
    // wins, as in registerStaticDeclarations; their entries leave staticRegistrationFailures. The declarations
    // whose descriptions were removed are not registered again by themselves (registerStaticDeclarations does it).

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

    /// Removes everything (staticRegistrationFailures included) and notifies listeners once per affected module.
    /// Every static declaration becomes registrable again.
    CYSIGYR_API void clear();

    /// Failed CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM static registrations ("name: reason"), e.g. a duplicate
    /// canonical name registered by two modules (registerStaticDeclarations returns a count, not errors). An entry
    /// goes away with its declaration (module unloaded), or when the declaration is registered after all.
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

    // --- Zero-copy field views and dotted paths ("place.x") --------------------------------------
    /// Typed view of the field named by `path` inside `instance` ("hp", "place.x", inherited fields included):
    /// no copy, no allocation. Every segment must have a direct offset; one reached through a virtual base
    /// fails with NotSupported. Empty segments fail with InvalidArgument, unknown names with NotFound.
    [[nodiscard]] CYSIGYR_API cysokl::Result<AnyView> fieldView(AnyView instance,
                                                                std::string_view path) const noexcept;
    /// Mutable counterpart: additionally fails with PermissionDenied when a segment is a `const` member.
    [[nodiscard]] CYSIGYR_API cysokl::Result<AnyMutView> fieldView(AnyMutView instance,
                                                                   std::string_view path) const noexcept;

    /// getField / setField through a dotted path: every segment but the last is entered through its offset,
    /// the last one is read / written by its getter / setter (so it may sit behind a virtual base).
    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> getFieldPath(AnyView instance,
                                                                   std::string_view path) const noexcept;
    [[nodiscard]] CYSIGYR_API cysokl::Status setFieldPath(AnyMutView instance, std::string_view path,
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
    friend void detail::unlinkStaticDeclaration(detail::StaticDeclaration& declaration) noexcept;

    bool removeOne(TypeId id, bool isEnum, bool checkOwner, ModuleId ownerModule);

    /// Registers the declarations this registry refused because of types it no longer has. `freed` (`count` TypeId
    /// values) is sorted. Called without the lock.
    void admitRefusedDeclarations(const u64* freed, usize count);
    /// Removes one entry of `canonicalName` from staticRegistrationFailures_, if there is one.
    void eraseStaticRegistrationFailure(std::string_view canonicalName) noexcept;

    // All of these are defined in TypeRegistry.cpp only.
    class ReadLock;     ///< The calling thread's part of the lock, shared.
    class WriteLock;    ///< Every part of the lock, exclusive.
    class StaleIndexes; ///< Indexes taken out under a WriteLock, destroyed after it.

    /// Runs `fn(const detail::ShardIndex*)` under the registry lock (nullptr: type not registered, or the index
    /// could not be built). Builds and caches the index on a miss.
    template <typename Fn>
    auto withFlatIndex(TypeId typeId, Fn&& fn) const noexcept;

    static constexpr usize kLockShards = 16;
    /// Together, the lock of everything below. Lock order: the parts by index, then flatIndexMutex_.
    mutable detail::RegistryLockShard shards_[kLockShards];
    std::atomic<u64> generation_{0}; ///< Set to a fresh unique value under the exclusive lock on every change.
    std::unordered_map<TypeId, std::shared_ptr<const TypeMeta>> types_;
    /// Lazily built flattened indexes, which the parts share; cleared on every type change. Written under the
    /// exclusive lock, or under one part of it and flatIndexMutex_.
    mutable std::unordered_map<TypeId, std::shared_ptr<const detail::FlatMemberIndex>> flatIndex_;
    mutable std::mutex flatIndexMutex_;
    std::unordered_map<TypeId, std::shared_ptr<const EnumMeta>> enums_;
    std::vector<IModuleLifecycleListener*> listeners_;
    std::vector<std::string> staticRegistrationFailures_;
};

/// Library convenience for a program without a host of its own (tools, tests, examples): owns a TypeRegistry,
/// installs it as TypeRegistry::global() and registers the static declarations, for the scope's lifetime. Make
/// one at the top of main(); everything it holds is released when it goes out of scope (on destruction the
/// previously installed registry, if any, is installed again).
class GlobalRegistryScope {
public:
    enum class Declarations : u8 { Register, Skip };

    explicit GlobalRegistryScope(Declarations declarations = Declarations::Register)
        : previous_(TypeRegistry::installedGlobal()) {
        TypeRegistry::installGlobal(&registry_);
        if (declarations == Declarations::Register) {
            static_cast<void>(registry_.registerStaticDeclarations());
        }
    }

    ~GlobalRegistryScope() {
        if (TypeRegistry::installedGlobal() == &registry_) {
            TypeRegistry::installGlobal(previous_);
        }
    }

    CY_NON_COPYABLE_NON_MOVABLE(GlobalRegistryScope);

    [[nodiscard]] TypeRegistry& registry() noexcept { return registry_; }
    [[nodiscard]] const TypeRegistry& registry() const noexcept { return registry_; }

private:
    TypeRegistry* previous_ = nullptr;
    TypeRegistry registry_;
};

} // namespace cysigyr
