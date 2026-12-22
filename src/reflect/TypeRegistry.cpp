// CySigyr - TypeRegistry.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/reflect/TypeRegistry.h"

#include "cysokl/diag/Assert.h"
#include "cysokl/hash/Hash.h"

#include "../core/Trace.h"

#include <algorithm>
#include <atomic>
#include <mutex>

namespace cysigyr {

namespace {

constexpr u32 kMaxInheritanceDepth = 32;

CYSIGYR_TRACE_VALUE_DEFINE(kTraceTypeCount, "CySigyr/Registry/Types", "types", UInt64);

/// The registry the host installed, if any (see TypeRegistry::installGlobal). The library never owns one.
std::atomic<TypeRegistry*> gGlobal{nullptr};

/// Process-wide source of registry generations: values are unique across all TypeRegistry instances, so a
/// (registry address, generation) pair can never be reused by a destroyed registry's successor.
std::atomic<u64> gNextGeneration{1};

[[nodiscard]] u64 nextGeneration() noexcept { return gNextGeneration.fetch_add(1, std::memory_order_relaxed); }

// The static declarations of the process, as a list threaded through the objects the macros make. Both are
// constant-initialized: a declaration of another file may link itself before this file's dynamic initialization
// has run. The lock is held for a few pointer reads / writes only, never across a call into a registry.
constinit std::atomic_flag gDeclarationsLock{};
constinit detail::StaticDeclaration* gDeclarations = nullptr;

struct DeclarationsGuard {
    DeclarationsGuard() noexcept {
        while (gDeclarationsLock.test_and_set(std::memory_order_acquire)) {
        }
    }
    ~DeclarationsGuard() { gDeclarationsLock.clear(std::memory_order_release); }
    CY_NON_COPYABLE_NON_MOVABLE(DeclarationsGuard);
};

/// Registers one declaration in `registry` and remembers the answer in it. True when registered.
bool applyDeclaration(detail::StaticDeclaration& declaration, TypeRegistry& registry) {
    const cysokl::Status status = declaration.apply(declaration, registry);
    const DeclarationsGuard guard;
    if (status.ok()) {
        declaration.registeredIn = &registry;
        declaration.refusedBy = nullptr;
        return true;
    }
    declaration.registeredIn = nullptr;
    declaration.refusedBy = &registry;
    return false;
}

/// `registry` was emptied (clear()): the declarations it held or refused are free to be registered again.
void forgetAllDeclarations(const TypeRegistry& registry) noexcept {
    const DeclarationsGuard guard;
    for (detail::StaticDeclaration* d = gDeclarations; d != nullptr; d = d->next) {
        if (d->registeredIn == &registry || d->refusedBy == &registry) {
            d->registeredIn = nullptr;
            d->refusedBy = nullptr;
        }
    }
}

/// `registry` dropped descriptions: the declarations that made them are free to be registered again. `removed`
/// (`count` TypeId values) is sorted. Returns how many declarations it refused because of them (same TypeId):
/// they stay refused until TypeRegistry::admitRefusedDeclarations. Allocates nothing.
[[nodiscard]] usize forgetDeclarations(const TypeRegistry& registry, const u64* removed, usize count) noexcept {
    const DeclarationsGuard guard;
    usize refused = 0;
    for (detail::StaticDeclaration* d = gDeclarations; d != nullptr; d = d->next) {
        if ((d->registeredIn == &registry || d->refusedBy == &registry) &&
            std::binary_search(removed, removed + count, d->typeId.value())) {
            d->registeredIn = nullptr;
            refused += d->refusedBy == &registry ? 1u : 0u;
        }
    }
    return refused;
}

/// The declarations `wanted` accepts, in the order they are registered in: by name, then module id. The list's own
/// order is the order of static initialization, which a linker is free to change, and a duplicate must always be
/// refused on the same side (the higher module id).
template <typename Wanted>
[[nodiscard]] std::vector<detail::StaticDeclaration*> sortedDeclarations(const Wanted& wanted) {
    std::vector<detail::StaticDeclaration*> out;
    usize count = 0;
    {
        const DeclarationsGuard guard;
        for (const detail::StaticDeclaration* d = gDeclarations; d != nullptr; d = d->next) {
            count += wanted(*d) ? 1u : 0u;
        }
    }
    out.reserve(count); // outside the spin lock: may allocate
    {
        const DeclarationsGuard guard;
        for (detail::StaticDeclaration* d = gDeclarations; d != nullptr && out.size() < count; d = d->next) {
            if (wanted(*d)) {
                out.push_back(d);
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const detail::StaticDeclaration* a, const detail::StaticDeclaration* b) {
        if (a->canonicalName != b->canonicalName) {
            return a->canonicalName < b->canonicalName;
        }
        return a->moduleId.value() < b->moduleId.value();
    });
    return out;
}

using TypeMap = std::unordered_map<TypeId, std::shared_ptr<const TypeMeta>>;

[[nodiscard]] AnyView adjustView(AnyView view, isize offset, TypeId targetType) noexcept {
    if (!view.isValid()) {
        return AnyView{};
    }
    const auto* adjusted = static_cast<const byte*>(view.rawPtr()) + offset;
    return AnyView::fromRaw(adjusted, targetType);
}

[[nodiscard]] AnyMutView adjustMutView(AnyMutView view, isize offset, TypeId targetType) noexcept {
    if (!view.isValid()) {
        return AnyMutView{};
    }
    auto* adjusted = static_cast<byte*>(view.rawPtr()) + offset;
    return AnyMutView::fromRaw(adjusted, targetType);
}

struct LookupHit {
    const void* member = nullptr;
    isize offset = 0;
    TypeId declaringTypeId{};
    const std::shared_ptr<const TypeMeta>* owner = nullptr;
};

/// Depth-first search through `typeId` and its bases (caller holds the registry lock).
template <typename Finder>
bool lookupRecursive(const TypeMap& types, TypeId typeId, const Finder& finder, isize offset, u32 depth,
                     LookupHit& hit) noexcept {
    if (depth > kMaxInheritanceDepth) {
        return false;
    }
    const auto it = types.find(typeId);
    if (it == types.end()) {
        return false;
    }
    if (const void* member = finder(*it->second)) {
        hit = LookupHit{member, offset, typeId, &it->second};
        return true;
    }
    for (const BaseClassMeta& b : it->second->bases) {
        if (lookupRecursive(types, b.baseTypeId, finder, offset + b.pointerOffset, depth + 1, hit)) {
            return true;
        }
    }
    return false;
}

template <typename ResultT, typename MemberT, typename Finder>
[[nodiscard]] ResultT lookupLocked(const TypeMap& types, TypeId typeId, const Finder& finder) noexcept {
    LookupHit hit{};
    if (!lookupRecursive(types, typeId, finder, 0, 0, hit)) {
        return ResultT{};
    }
    // Copying the shared_ptr under the lock keeps the declaring TypeMeta alive after the lock is released.
    return ResultT{static_cast<const MemberT*>(hit.member), hit.offset, hit.declaringTypeId, *hit.owner};
}

void fillNameHashes(TypeMeta& meta) noexcept {
    for (FieldMeta& f : meta.fields) {
        f.nameHash = cysokl::xxh64(f.name);
    }
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    for (MethodMeta& m : meta.methods) {
        m.nameHash = cysokl::xxh64(m.name);
    }
    for (SignalMeta& s : meta.signals) {
        s.nameHash = cysokl::xxh64(s.name);
    }
#endif
}

template <typename MetaPtr>
[[nodiscard]] std::vector<MetaPtr> sortedByName(std::vector<MetaPtr> items) {
    std::sort(items.begin(), items.end(),
              [](const MetaPtr& a, const MetaPtr& b) { return a->canonicalName < b->canonicalName; });
    return items;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// Flattened member index (O2): own + inherited members resolved once per type, then one hash probe per lookup.
// ---------------------------------------------------------------------------------------------------------

namespace detail {

/// Keys are already uniformly distributed (XXH64 name hashes, ids derived from them): identity hashing.
struct IdentityHash {
    [[nodiscard]] usize operator()(u64 v) const noexcept { return static_cast<usize>(v ^ (v >> 32)); }
};

template <typename MemberT>
struct FlatEntry {
    const MemberT* member = nullptr;
    isize offset = 0;          ///< Byte delta from the looked-up type to the declaring type.
    TypeId declaringTypeId{};
    u32 owner = 0;             ///< Index into FlatMemberIndex::owners.
};

template <typename MemberT>
struct FlatTable {
    std::unordered_map<u64, FlatEntry<MemberT>, IdentityHash> byName;
    std::unordered_map<u64, FlatEntry<MemberT>, IdentityHash> byId;
    bool nameCollision = false; ///< Two distinct names share an XXH64 hash: name lookups use the slow path.

    /// Members are added in depth-first order (own members, then each base in declaration order): the first
    /// entry for a key wins, exactly like the recursive search it replaces (a derived member hides a base one).
    void add(const MemberT& m, u64 id, isize offset, TypeId declaringTypeId, u32 owner) {
        const FlatEntry<MemberT> entry{&m, offset, declaringTypeId, owner};
        const auto [it, inserted] = byName.try_emplace(m.nameHash, entry);
        if (!inserted && it->second.member->name != m.name) {
            nameCollision = true;
        }
        byId.try_emplace(id, entry);
    }

    [[nodiscard]] const FlatEntry<MemberT>* findByName(u64 hash, std::string_view name) const noexcept {
        const auto it = byName.find(hash);
        return it != byName.end() && it->second.member->name == name ? &it->second : nullptr;
    }

    [[nodiscard]] const FlatEntry<MemberT>* findById(u64 id) const noexcept {
        const auto it = byId.find(id);
        return it != byId.end() ? &it->second : nullptr;
    }
};

struct FlatMemberIndex {
    std::vector<std::shared_ptr<const TypeMeta>> owners;  ///< Every TypeMeta the entries point into.
    std::vector<std::pair<TypeId, isize>> ancestors;      ///< Self (offset 0) and every base, depth-first.
    FlatTable<FieldMeta> fields;
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    FlatTable<MethodMeta> methods;
    FlatTable<SignalMeta> signals;
#endif
};

} // namespace detail

namespace {

void flattenInto(const TypeMap& types, TypeId typeId, isize offset, u32 depth, detail::FlatMemberIndex& idx) {
    if (depth > kMaxInheritanceDepth) {
        return;
    }
    // A declared base that is not registered is still a valid cast target (same as computeBaseOffset).
    idx.ancestors.emplace_back(typeId, offset);
    const auto it = types.find(typeId);
    if (it == types.end()) {
        return;
    }
    const TypeMeta& t = *it->second;
    const auto owner = static_cast<u32>(idx.owners.size());
    idx.owners.push_back(it->second);
    for (const FieldMeta& f : t.fields) {
        idx.fields.add(f, f.id.value(), offset, typeId, owner);
    }
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    for (const MethodMeta& m : t.methods) {
        idx.methods.add(m, m.id.value(), offset, typeId, owner);
    }
    for (const SignalMeta& sig : t.signals) {
        idx.signals.add(sig, sig.id.value(), offset, typeId, owner);
    }
#endif
    for (const BaseClassMeta& b : t.bases) {
        flattenInto(types, b.baseTypeId, offset + b.pointerOffset, depth + 1, idx);
    }
}

template <typename ResultT, typename MemberT>
[[nodiscard]] ResultT flatResult(const detail::FlatMemberIndex& idx, const detail::FlatEntry<MemberT>* e) noexcept {
    if (e == nullptr) {
        return ResultT{};
    }
    // Copying the owner shared_ptr under the lock keeps the declaring TypeMeta alive after the lock is released.
    return ResultT{e->member, e->offset, e->declaringTypeId, idx.owners[e->owner]};
}

} // namespace

template <typename Fn>
auto TypeRegistry::withFlatIndex(TypeId typeId, Fn&& fn) const noexcept {
    {
        std::shared_lock lock(mutex_);
        if (const auto it = flatIndex_.find(typeId); it != flatIndex_.end()) {
            return fn(it->second.get());
        }
        if (types_.find(typeId) == types_.end()) {
            return fn(nullptr);
        }
    }
    // Miss: build under the exclusive lock (once per type until the next registration change).
    std::unique_lock lock(mutex_);
    if (const auto it = flatIndex_.find(typeId); it != flatIndex_.end()) {
        return fn(it->second.get());
    }
    if (types_.find(typeId) == types_.end()) {
        return fn(nullptr);
    }
    const detail::FlatMemberIndex* built = nullptr;
    try {
        auto idx = std::make_shared<detail::FlatMemberIndex>();
        flattenInto(types_, typeId, 0, 0, *idx);
        built = idx.get();
        flatIndex_.emplace(typeId, std::move(idx));
    } catch (...) {
        built = nullptr; // Out of memory: callers fall back to the recursive search.
    }
    return fn(built);
}

TypeRegistry& TypeRegistry::global() noexcept {
    TypeRegistry* const registry = gGlobal.load(std::memory_order_acquire);
    if (registry == nullptr) {
        CY_PANIC("cysigyr::TypeRegistry::global() called while no registry is installed "
                 "(install one with TypeRegistry::installGlobal or GlobalRegistryScope)");
    }
    return *registry;
}

TypeRegistry* TypeRegistry::installedGlobal() noexcept { return gGlobal.load(std::memory_order_acquire); }

bool TypeRegistry::isGlobalAlive() noexcept { return gGlobal.load(std::memory_order_acquire) != nullptr; }

void TypeRegistry::installGlobal(TypeRegistry* registry) noexcept {
    gGlobal.store(registry, std::memory_order_release);
}

TypeRegistry::~TypeRegistry() {
    TypeRegistry* self = this;
    gGlobal.compare_exchange_strong(self, nullptr, std::memory_order_acq_rel);
    const DeclarationsGuard guard;
    for (detail::StaticDeclaration* d = gDeclarations; d != nullptr; d = d->next) {
        if (d->registeredIn == this) {
            d->registeredIn = nullptr;
        }
        if (d->refusedBy == this) {
            d->refusedBy = nullptr;
        }
    }
}

usize TypeRegistry::registerStaticDeclarations() {
    CYSIGYR_TRACE_SCOPE("CySigyr/Registry/RegisterStaticDeclarations");
    // The list is copied first: registering allocates and takes the registry lock, which the list lock must
    // never wait for.
    usize registered = 0;
    for (detail::StaticDeclaration* declaration : sortedDeclarations([this](const detail::StaticDeclaration& d) {
             return d.registeredIn == nullptr && d.refusedBy != this;
         })) {
        registered += applyDeclaration(*declaration, *this) ? 1u : 0u;
    }
    return registered;
}

void TypeRegistry::admitRefusedDeclarations(const u64* freed, usize count) {
    const auto candidates = sortedDeclarations([this, freed, count](const detail::StaticDeclaration& d) {
        return d.refusedBy == this && std::binary_search(freed, freed + count, d.typeId.value());
    });
    // Their refusals are over; whoever is refused again (several candidates for one name) is recorded again.
    for (const detail::StaticDeclaration* declaration : candidates) {
        eraseStaticRegistrationFailure(declaration->canonicalName);
    }
    for (detail::StaticDeclaration* declaration : candidates) {
        static_cast<void>(applyDeclaration(*declaration, *this));
    }
}

void TypeRegistry::eraseStaticRegistrationFailure(std::string_view canonicalName) noexcept {
    std::unique_lock lock(mutex_);
    const auto it = std::find_if(staticRegistrationFailures_.begin(), staticRegistrationFailures_.end(),
                                 [&](const std::string& entry) {
                                     return entry.size() > canonicalName.size() && entry[canonicalName.size()] == ':' &&
                                            std::string_view(entry).substr(0, canonicalName.size()) == canonicalName;
                                 });
    if (it != staticRegistrationFailures_.end()) {
        staticRegistrationFailures_.erase(it);
    }
}

usize TypeRegistry::staticDeclarationCount() noexcept {
    const DeclarationsGuard guard;
    usize count = 0;
    for (const detail::StaticDeclaration* d = gDeclarations; d != nullptr; d = d->next) {
        ++count;
    }
    return count;
}

namespace detail {

void linkStaticDeclaration(StaticDeclaration& declaration) noexcept {
    {
        const DeclarationsGuard guard;
        declaration.previous = nullptr;
        declaration.next = gDeclarations;
        if (gDeclarations != nullptr) {
            gDeclarations->previous = &declaration;
        }
        gDeclarations = &declaration;
    }
    // A module loaded while the host runs: its types are wanted now.
    if (TypeRegistry* const registry = gGlobal.load(std::memory_order_acquire)) {
        static_cast<void>(applyDeclaration(declaration, *registry));
    }
}

void unlinkStaticDeclaration(StaticDeclaration& declaration) noexcept {
    TypeRegistry* holder = nullptr;
    TypeRegistry* refuser = nullptr;
    {
        const DeclarationsGuard guard;
        holder = declaration.registeredIn;
        refuser = declaration.refusedBy;
        declaration.registeredIn = nullptr;
        declaration.refusedBy = nullptr;
        if (declaration.previous != nullptr) {
            declaration.previous->next = declaration.next;
        } else if (gDeclarations == &declaration) {
            gDeclarations = declaration.next;
        }
        if (declaration.next != nullptr) {
            declaration.next->previous = declaration.previous;
        }
        declaration.next = nullptr;
        declaration.previous = nullptr;
    }
    if (refuser != nullptr) {
        refuser->eraseStaticRegistrationFailure(declaration.canonicalName); // refused, and now gone
    }
    // Only what this declaration registered, and only while this module still owns it. A newer version of the
    // module, loaded before the old one goes, was refused until now: the registry takes its description then.
    if (holder != nullptr) {
        if (declaration.isEnum) {
            holder->unregisterEnum(declaration.typeId, declaration.moduleId);
        } else {
            holder->unregisterType(declaration.typeId, declaration.moduleId);
        }
    }
}

} // namespace detail

cysokl::Status TypeRegistry::registerType(TypeMeta meta) {
    if (!meta.id.isValid() || meta.canonicalName.empty()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "TypeMeta requires a valid canonical name and TypeId");
    }
    if (TypeId::fromName(meta.canonicalName) != meta.id) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "TypeMeta id does not match XXH64 of canonicalName");
    }
    CYSIGYR_TRACE_SCOPE("CySigyr/Registry/RegisterType");
    fillNameHashes(meta);
    auto owned = std::make_shared<const TypeMeta>(std::move(meta));

    decltype(flatIndex_) staleIndex; // destroyed after the lock is released
    std::unique_lock lock(mutex_);
    if (const auto it = types_.find(owned->id); it != types_.end()) {
        if (it->second->canonicalName != owned->canonicalName) {
            return cysokl::Status(cysokl::ErrorCode::Internal, "TypeId XXH64 hash collision between distinct names");
        }
        return cysokl::Status(cysokl::ErrorCode::AlreadyExists, "Type already registered");
    }
    if (enums_.find(owned->id) != enums_.end()) {
        return cysokl::Status(cysokl::ErrorCode::AlreadyExists, "TypeId already registered as an enum");
    }
    const TypeId id = owned->id;
    types_.emplace(id, std::move(owned));
    staleIndex.swap(flatIndex_); // a new type can be a base of an already indexed type
    generation_.store(nextGeneration(), std::memory_order_release);
    CYSIGYR_TRACE_VALUE_SET(kTraceTypeCount, static_cast<u64>(types_.size()));
    return cysokl::Status::success();
}

cysokl::Status TypeRegistry::registerEnum(EnumMeta meta) {
    if (!meta.id.isValid() || meta.canonicalName.empty()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "EnumMeta requires a valid canonical name and TypeId");
    }
    if (TypeId::fromName(meta.canonicalName) != meta.id) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "EnumMeta id does not match XXH64 of canonicalName");
    }
    CYSIGYR_TRACE_SCOPE("CySigyr/Registry/RegisterEnum");
    auto owned = std::make_shared<const EnumMeta>(std::move(meta));

    std::unique_lock lock(mutex_);
    if (const auto it = enums_.find(owned->id); it != enums_.end()) {
        if (it->second->canonicalName != owned->canonicalName) {
            return cysokl::Status(cysokl::ErrorCode::Internal, "Enum TypeId XXH64 hash collision");
        }
        return cysokl::Status(cysokl::ErrorCode::AlreadyExists, "Enum already registered");
    }
    if (types_.find(owned->id) != types_.end()) {
        return cysokl::Status(cysokl::ErrorCode::AlreadyExists, "TypeId already registered as a type");
    }
    const TypeId id = owned->id;
    enums_.emplace(id, std::move(owned));
    generation_.store(nextGeneration(), std::memory_order_release);
    return cysokl::Status::success();
}

bool TypeRegistry::removeOne(TypeId id, bool isEnum, bool checkOwner, ModuleId ownerModule) {
    std::shared_ptr<const void> doomed; // keeps the metadata alive while listeners run
    decltype(flatIndex_) staleIndex;
    ModuleId removedOwner{};
    std::vector<IModuleLifecycleListener*> listenersSnapshot;
    {
        std::unique_lock lock(mutex_);
        if (isEnum) {
            const auto it = enums_.find(id);
            if (it == enums_.end() || (checkOwner && it->second->moduleId != ownerModule)) {
                return false;
            }
            removedOwner = it->second->moduleId;
            doomed = std::move(it->second);
            enums_.erase(it);
        } else {
            const auto it = types_.find(id);
            if (it == types_.end() || (checkOwner && it->second->moduleId != ownerModule)) {
                return false;
            }
            removedOwner = it->second->moduleId;
            doomed = std::move(it->second);
            types_.erase(it);
            staleIndex.swap(flatIndex_);
        }
        generation_.store(nextGeneration(), std::memory_order_release);
        listenersSnapshot = listeners_;
    }
    const u64 removed = id.value();
    const usize refused = forgetDeclarations(*this, &removed, 1);
    for (IModuleLifecycleListener* listener : listenersSnapshot) {
        if (listener != nullptr) {
            listener->onTypeUnregistered(id, removedOwner);
        }
    }
    if (refused > 0) {
        admitRefusedDeclarations(&removed, 1);
    }
    return true;
}

bool TypeRegistry::unregisterType(TypeId id) { return removeOne(id, false, false, ModuleId{}); }

bool TypeRegistry::unregisterEnum(TypeId id) { return removeOne(id, true, false, ModuleId{}); }

bool TypeRegistry::unregisterType(TypeId id, ModuleId ownerModule) { return removeOne(id, false, true, ownerModule); }

bool TypeRegistry::unregisterEnum(TypeId id, ModuleId ownerModule) { return removeOne(id, true, true, ownerModule); }

usize TypeRegistry::unregisterModule(ModuleId moduleId) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Registry/UnregisterModule");
    usize removed = 0;
    std::vector<std::shared_ptr<const TypeMeta>> doomedTypes;
    std::vector<std::shared_ptr<const EnumMeta>> doomedEnums;
    std::vector<IModuleLifecycleListener*> listenersSnapshot;
    decltype(flatIndex_) staleIndex;
    {
        std::unique_lock lock(mutex_);
        for (auto it = types_.begin(); it != types_.end();) {
            if (it->second->moduleId == moduleId) {
                doomedTypes.push_back(std::move(it->second));
                it = types_.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
        if (!doomedTypes.empty()) {
            staleIndex.swap(flatIndex_);
        }
        for (auto it = enums_.begin(); it != enums_.end();) {
            if (it->second->moduleId == moduleId) {
                doomedEnums.push_back(std::move(it->second));
                it = enums_.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
        if (removed > 0) {
            generation_.store(nextGeneration(), std::memory_order_release);
        }
        CYSIGYR_TRACE_VALUE_SET(kTraceTypeCount, static_cast<u64>(types_.size()));
        listenersSnapshot = listeners_;
    }

    std::vector<u64> removedIds;
    usize refused = 0;
    if (removed > 0) {
        removedIds.reserve(removed);
        for (const auto& meta : doomedTypes) {
            removedIds.push_back(meta->id.value());
        }
        for (const auto& meta : doomedEnums) {
            removedIds.push_back(meta->id.value());
        }
        std::sort(removedIds.begin(), removedIds.end());
        refused = forgetDeclarations(*this, removedIds.data(), removedIds.size());
    }

    // Notify listeners outside the lock while doomed metadata stays alive until caches are purged. Metadata
    // still referenced by an in-flight dispatch (lookup results hold a shared_ptr) outlives this scope safely.
    for (IModuleLifecycleListener* listener : listenersSnapshot) {
        if (listener != nullptr) {
            listener->onModuleUnregistered(moduleId);
        }
    }
    if (refused > 0) {
        admitRefusedDeclarations(removedIds.data(), removedIds.size());
    }
    return removed;
}

void TypeRegistry::addModuleListener(IModuleLifecycleListener* listener) {
    if (listener == nullptr) {
        return;
    }
    std::unique_lock lock(mutex_);
    if (std::find(listeners_.begin(), listeners_.end(), listener) == listeners_.end()) {
        listeners_.push_back(listener);
    }
}

void TypeRegistry::removeModuleListener(IModuleLifecycleListener* listener) {
    if (listener == nullptr) {
        return;
    }
    std::unique_lock lock(mutex_);
    listeners_.erase(std::remove(listeners_.begin(), listeners_.end(), listener), listeners_.end());
}

void TypeRegistry::clear() {
    CYSIGYR_TRACE_SCOPE("CySigyr/Registry/Clear");
    TypeMap doomedTypes;
    std::unordered_map<TypeId, std::shared_ptr<const EnumMeta>> doomedEnums;
    std::vector<IModuleLifecycleListener*> listenersSnapshot;
    decltype(flatIndex_) staleIndex;
    {
        std::unique_lock lock(mutex_);
        doomedTypes.swap(types_);
        staleIndex.swap(flatIndex_);
        generation_.store(nextGeneration(), std::memory_order_release);
        doomedEnums.swap(enums_);
        staticRegistrationFailures_.clear(); // the declarations are retried on the next registerStaticDeclarations
        listenersSnapshot = listeners_;
    }
    CYSIGYR_TRACE_VALUE_SET(kTraceTypeCount, u64{0});
    forgetAllDeclarations(*this);
    std::vector<ModuleId> modules;
    for (const auto& [id, meta] : doomedTypes) {
        if (std::find(modules.begin(), modules.end(), meta->moduleId) == modules.end()) {
            modules.push_back(meta->moduleId);
        }
    }
    for (const auto& [id, meta] : doomedEnums) {
        if (std::find(modules.begin(), modules.end(), meta->moduleId) == modules.end()) {
            modules.push_back(meta->moduleId);
        }
    }
    for (const ModuleId moduleId : modules) {
        for (IModuleLifecycleListener* listener : listenersSnapshot) {
            if (listener != nullptr) {
                listener->onModuleUnregistered(moduleId);
            }
        }
    }
}

std::vector<std::string> TypeRegistry::staticRegistrationFailures() const {
    std::shared_lock lock(mutex_);
    return staticRegistrationFailures_;
}

void TypeRegistry::recordStaticRegistrationFailure(std::string_view canonicalName, const cysokl::Status& status) {
    std::string entry(canonicalName);
    entry += ": ";
    entry += status.message();
    CYSIGYR_TRACE_LOG(Warning, "CySigyr/Registry", entry.c_str());
    std::unique_lock lock(mutex_);
    staticRegistrationFailures_.push_back(std::move(entry));
}

const TypeMeta* TypeRegistry::findType(TypeId id) const noexcept {
    if (!id.isValid()) {
        return nullptr;
    }
    std::shared_lock lock(mutex_);
    const auto it = types_.find(id);
    return it != types_.end() ? it->second.get() : nullptr;
}

const TypeMeta* TypeRegistry::findType(std::string_view canonicalName) const noexcept {
    const TypeId id = TypeId::fromName(canonicalName);
    if (!id.isValid()) {
        return nullptr;
    }
    std::shared_lock lock(mutex_);
    const auto it = types_.find(id);
    if (it != types_.end() && it->second->canonicalName == canonicalName) {
        return it->second.get();
    }
    return nullptr;
}

std::shared_ptr<const TypeMeta> TypeRegistry::findTypeShared(TypeId id) const noexcept {
    if (!id.isValid()) {
        return nullptr;
    }
    std::shared_lock lock(mutex_);
    const auto it = types_.find(id);
    return it != types_.end() ? it->second : nullptr;
}

const EnumMeta* TypeRegistry::findEnum(TypeId id) const noexcept {
    if (!id.isValid()) {
        return nullptr;
    }
    std::shared_lock lock(mutex_);
    const auto it = enums_.find(id);
    return it != enums_.end() ? it->second.get() : nullptr;
}

const EnumMeta* TypeRegistry::findEnum(std::string_view canonicalName) const noexcept {
    const TypeId id = TypeId::fromName(canonicalName);
    if (!id.isValid()) {
        return nullptr;
    }
    std::shared_lock lock(mutex_);
    const auto it = enums_.find(id);
    if (it != enums_.end() && it->second->canonicalName == canonicalName) {
        return it->second.get();
    }
    return nullptr;
}

std::shared_ptr<const EnumMeta> TypeRegistry::findEnumShared(TypeId id) const noexcept {
    if (!id.isValid()) {
        return nullptr;
    }
    std::shared_lock lock(mutex_);
    const auto it = enums_.find(id);
    return it != enums_.end() ? it->second : nullptr;
}

usize TypeRegistry::typeCount() const noexcept {
    std::shared_lock lock(mutex_);
    return types_.size();
}

u64 TypeRegistry::generation() const noexcept { return generation_.load(std::memory_order_acquire); }

usize TypeRegistry::enumCount() const noexcept {
    std::shared_lock lock(mutex_);
    return enums_.size();
}

std::vector<const TypeMeta*> TypeRegistry::allTypesSorted() const {
    std::vector<const TypeMeta*> out;
    {
        std::shared_lock lock(mutex_);
        out.reserve(types_.size());
        for (const auto& [id, ptr] : types_) {
            out.push_back(ptr.get());
        }
    }
    return sortedByName(std::move(out));
}

std::vector<const EnumMeta*> TypeRegistry::allEnumsSorted() const {
    std::vector<const EnumMeta*> out;
    {
        std::shared_lock lock(mutex_);
        out.reserve(enums_.size());
        for (const auto& [id, ptr] : enums_) {
            out.push_back(ptr.get());
        }
    }
    return sortedByName(std::move(out));
}

std::vector<std::shared_ptr<const TypeMeta>> TypeRegistry::typesSnapshotSorted() const {
    std::vector<std::shared_ptr<const TypeMeta>> out;
    {
        std::shared_lock lock(mutex_);
        out.reserve(types_.size());
        for (const auto& [id, ptr] : types_) {
            out.push_back(ptr);
        }
    }
    return sortedByName(std::move(out));
}

std::vector<std::shared_ptr<const EnumMeta>> TypeRegistry::enumsSnapshotSorted() const {
    std::vector<std::shared_ptr<const EnumMeta>> out;
    {
        std::shared_lock lock(mutex_);
        out.reserve(enums_.size());
        for (const auto& [id, ptr] : enums_) {
            out.push_back(ptr);
        }
    }
    return sortedByName(std::move(out));
}

namespace {

bool computeBaseOffsetLocked(const TypeMap& types, TypeId derived, TypeId base, isize accumulated, isize& outOffset,
                             u32 depth) noexcept {
    if (depth > kMaxInheritanceDepth) {
        return false;
    }
    if (derived == base) {
        outOffset = accumulated;
        return true;
    }
    const auto it = types.find(derived);
    if (it == types.end()) {
        return false;
    }
    for (const BaseClassMeta& b : it->second->bases) {
        if (computeBaseOffsetLocked(types, b.baseTypeId, base, accumulated + b.pointerOffset, outOffset, depth + 1)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool TypeRegistry::isDerivedFrom(TypeId derived, TypeId base) const noexcept {
    isize ignored = 0;
    return computeBaseOffset(derived, base, ignored);
}

bool TypeRegistry::computeBaseOffset(TypeId derived, TypeId base, isize& outOffset) const noexcept {
    if (!derived.isValid() || !base.isValid()) {
        return false;
    }
    if (derived == base) {
        outOffset = 0;
        return true;
    }
    return withFlatIndex(derived, [&](const detail::FlatMemberIndex* idx) noexcept -> bool {
        if (idx == nullptr) {
            return computeBaseOffsetLocked(types_, derived, base, 0, outOffset, 0);
        }
        for (const auto& [ancestor, offset] : idx->ancestors) {
            if (ancestor == base) {
                outOffset = offset;
                return true;
            }
        }
        return false;
    });
}

AnyView TypeRegistry::castToBase(AnyView instance, TypeId baseTypeId) const noexcept {
    isize offset = 0;
    if (!instance.isValid() || !computeBaseOffset(instance.typeId(), baseTypeId, offset)) {
        return AnyView{};
    }
    return adjustView(instance, offset, baseTypeId);
}

AnyMutView TypeRegistry::castToBase(AnyMutView instance, TypeId baseTypeId) const noexcept {
    isize offset = 0;
    if (!instance.isValid() || !computeBaseOffset(instance.typeId(), baseTypeId, offset)) {
        return AnyMutView{};
    }
    return adjustMutView(instance, offset, baseTypeId);
}

FieldLookupResult TypeRegistry::findFieldRecursive(TypeId typeId, std::string_view fieldName) const noexcept {
    const u64 hash = cysokl::xxh64(fieldName);
    return withFlatIndex(typeId, [&](const detail::FlatMemberIndex* idx) noexcept {
        if (idx != nullptr && !idx->fields.nameCollision) {
            return flatResult<FieldLookupResult>(*idx, idx->fields.findByName(hash, fieldName));
        }
        return lookupLocked<FieldLookupResult, FieldMeta>(
            types_, typeId, [&](const TypeMeta& t) noexcept { return t.findFieldByNameHash(hash, fieldName); });
    });
}

FieldLookupResult TypeRegistry::findFieldByIdRecursive(TypeId typeId, FieldId fieldId) const noexcept {
    return withFlatIndex(typeId, [&](const detail::FlatMemberIndex* idx) noexcept {
        if (idx != nullptr) {
            return flatResult<FieldLookupResult>(*idx, idx->fields.findById(fieldId.value()));
        }
        return lookupLocked<FieldLookupResult, FieldMeta>(
            types_, typeId, [&](const TypeMeta& t) noexcept { return t.findFieldById(fieldId); });
    });
}

namespace {

[[nodiscard]] cysokl::Result<Variant> getFoundField(const FieldLookupResult& found, AnyView instance) noexcept {
    if (!found) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Field not found");
    }
    return found.field->get(adjustView(instance, found.baseOffset, found.declaringTypeId));
}

[[nodiscard]] cysokl::Status setFoundField(const FieldLookupResult& found, AnyMutView instance,
                                           const Variant& value) noexcept {
    if (!found) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Field not found");
    }
    return found.field->set(adjustMutView(instance, found.baseOffset, found.declaringTypeId), value);
}

} // namespace

cysokl::Result<Variant> TypeRegistry::getField(AnyView instance, std::string_view fieldName) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for getField");
    }
    return getFoundField(findFieldRecursive(instance.typeId(), fieldName), instance);
}

cysokl::Result<Variant> TypeRegistry::getField(AnyView instance, FieldId fieldId) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for getField");
    }
    return getFoundField(findFieldByIdRecursive(instance.typeId(), fieldId), instance);
}

cysokl::Status TypeRegistry::setField(AnyMutView instance, std::string_view fieldName,
                                      const Variant& value) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for setField");
    }
    return setFoundField(findFieldRecursive(instance.typeId(), fieldName), instance, value);
}

cysokl::Status TypeRegistry::setField(AnyMutView instance, FieldId fieldId, const Variant& value) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for setField");
    }
    return setFoundField(findFieldByIdRecursive(instance.typeId(), fieldId), instance, value);
}

namespace {

/// Splits off the first segment of a dotted field path. Returns false for an empty segment.
[[nodiscard]] bool nextSegment(std::string_view& rest, std::string_view& segment, bool& last) noexcept {
    const usize dot = rest.find('.');
    last = dot == std::string_view::npos;
    segment = last ? rest : rest.substr(0, dot);
    rest = last ? std::string_view{} : rest.substr(dot + 1);
    return !segment.empty();
}

/// Walks `path` from `instance` through direct offsets. With `stopBeforeLast`, the walk stops at the owner of
/// the last segment and returns its lookup in `lastField` (the view is then the adjusted owner view).
template <typename ViewT>
[[nodiscard]] cysokl::Result<ViewT> walkFieldPath(const TypeRegistry& registry, ViewT instance, std::string_view path,
                                                  bool stopBeforeLast, FieldLookupResult* lastField) noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for a field path");
    }
    ViewT current = instance;
    std::string_view rest = path;
    std::string_view segment;
    bool last = false;
    while (true) {
        if (!nextSegment(rest, segment, last)) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Empty segment in field path");
        }
        FieldLookupResult found = registry.findFieldRecursive(current.typeId(), segment);
        if (!found) {
            return cysokl::Status(cysokl::ErrorCode::NotFound, "Field not found");
        }
        ViewT owner;
        if constexpr (std::is_same_v<ViewT, AnyView>) {
            owner = adjustView(current, found.baseOffset, found.declaringTypeId);
        } else {
            owner = adjustMutView(current, found.baseOffset, found.declaringTypeId);
        }
        if (last && stopBeforeLast) {
            *lastField = std::move(found);
            return owner;
        }
        if constexpr (!std::is_same_v<ViewT, AnyView>) {
            if (found.field->isConstMember) {
                return cysokl::Status(cysokl::ErrorCode::PermissionDenied, "Field is a const member");
            }
        }
        const ViewT next = found.field->view(owner);
        if (!next.isValid()) {
            return cysokl::Status(cysokl::ErrorCode::NotSupported,
                                  "Field has no direct offset (reached through a virtual base)");
        }
        if (last) {
            return next;
        }
        current = next;
    }
}

} // namespace

cysokl::Result<AnyView> TypeRegistry::fieldView(AnyView instance, std::string_view path) const noexcept {
    return walkFieldPath(*this, instance, path, false, nullptr);
}

cysokl::Result<AnyMutView> TypeRegistry::fieldView(AnyMutView instance, std::string_view path) const noexcept {
    return walkFieldPath(*this, instance, path, false, nullptr);
}

cysokl::Result<Variant> TypeRegistry::getFieldPath(AnyView instance, std::string_view path) const noexcept {
    FieldLookupResult found;
    auto owner = walkFieldPath(*this, instance, path, true, &found);
    if (owner.failed()) {
        return owner.status();
    }
    return found.field->get(owner.value());
}

cysokl::Status TypeRegistry::setFieldPath(AnyMutView instance, std::string_view path,
                                          const Variant& value) const noexcept {
    FieldLookupResult found;
    auto owner = walkFieldPath(*this, instance, path, true, &found);
    if (owner.failed()) {
        return owner.status();
    }
    return found.field->set(owner.value(), value);
}

#if CYSIGYR_WITH_SCRIPT_BINDINGS

MethodLookupResult TypeRegistry::findMethodRecursive(TypeId typeId, std::string_view methodName) const noexcept {
    const u64 hash = cysokl::xxh64(methodName);
    return withFlatIndex(typeId, [&](const detail::FlatMemberIndex* idx) noexcept {
        if (idx != nullptr && !idx->methods.nameCollision) {
            return flatResult<MethodLookupResult>(*idx, idx->methods.findByName(hash, methodName));
        }
        return lookupLocked<MethodLookupResult, MethodMeta>(
            types_, typeId, [&](const TypeMeta& t) noexcept { return t.findMethodByNameHash(hash, methodName); });
    });
}

MethodLookupResult TypeRegistry::findMethodByIdRecursive(TypeId typeId, MethodId methodId) const noexcept {
    return withFlatIndex(typeId, [&](const detail::FlatMemberIndex* idx) noexcept {
        if (idx != nullptr) {
            return flatResult<MethodLookupResult>(*idx, idx->methods.findById(methodId.value()));
        }
        return lookupLocked<MethodLookupResult, MethodMeta>(
            types_, typeId, [&](const TypeMeta& t) noexcept { return t.findMethodById(methodId); });
    });
}

SignalLookupResult TypeRegistry::findSignalRecursive(TypeId typeId, std::string_view signalName) const noexcept {
    const u64 hash = cysokl::xxh64(signalName);
    return withFlatIndex(typeId, [&](const detail::FlatMemberIndex* idx) noexcept {
        if (idx != nullptr && !idx->signals.nameCollision) {
            return flatResult<SignalLookupResult>(*idx, idx->signals.findByName(hash, signalName));
        }
        return lookupLocked<SignalLookupResult, SignalMeta>(
            types_, typeId, [&](const TypeMeta& t) noexcept { return t.findSignalByNameHash(hash, signalName); });
    });
}

namespace {

[[nodiscard]] cysokl::Result<Variant> invokeFound(const MethodLookupResult& found, AnyMutView instance,
                                                  cysokl::Span<const Variant> args) noexcept {
    if (!found) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Method not found");
    }
    return found.method->invoke(adjustMutView(instance, found.baseOffset, found.declaringTypeId), args);
}

[[nodiscard]] cysokl::Result<Variant> invokeConstFound(const MethodLookupResult& found, AnyView instance,
                                                       cysokl::Span<const Variant> args) noexcept {
    if (!found) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Method not found");
    }
    return found.method->invokeConst(adjustView(instance, found.baseOffset, found.declaringTypeId), args);
}

} // namespace

cysokl::Result<Variant> TypeRegistry::invoke(AnyMutView instance, std::string_view methodName,
                                             cysokl::Span<const Variant> args) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for invoke");
    }
    return invokeFound(findMethodRecursive(instance.typeId(), methodName), instance, args);
}

cysokl::Result<Variant> TypeRegistry::invoke(AnyMutView instance, MethodId methodId,
                                             cysokl::Span<const Variant> args) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for invoke");
    }
    return invokeFound(findMethodByIdRecursive(instance.typeId(), methodId), instance, args);
}

cysokl::Result<Variant> TypeRegistry::invokeConst(AnyView instance, std::string_view methodName,
                                                  cysokl::Span<const Variant> args) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for invokeConst");
    }
    return invokeConstFound(findMethodRecursive(instance.typeId(), methodName), instance, args);
}

cysokl::Result<Variant> TypeRegistry::invokeConst(AnyView instance, MethodId methodId,
                                                  cysokl::Span<const Variant> args) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for invokeConst");
    }
    return invokeConstFound(findMethodByIdRecursive(instance.typeId(), methodId), instance, args);
}

cysokl::Result<Variant> TypeRegistry::invokeStatic(TypeId typeId, std::string_view methodName,
                                                   cysokl::Span<const Variant> args) const noexcept {
    const MethodLookupResult found = findMethodRecursive(typeId, methodName);
    if (!found) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Static method not found");
    }
    if (!found.method->isStatic()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Method is not static");
    }
    return found.method->invoke(AnyMutView{}, args);
}

cysokl::Result<SignalConnectionId> TypeRegistry::connectSignal(AnyMutView instance, std::string_view signalName,
                                                               SignalRawCallback callback, void* userData,
                                                               ModuleId ownerModule,
                                                               SignalUserDataDeleter deleter) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for connectSignal");
    }
    const SignalLookupResult found = findSignalRecursive(instance.typeId(), signalName);
    if (!found) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Signal not found");
    }
    return found.signal->connectRaw(adjustMutView(instance, found.baseOffset, found.declaringTypeId), callback,
                                    userData, ownerModule, deleter);
}

cysokl::Status TypeRegistry::disconnectSignal(AnyMutView instance, std::string_view signalName,
                                              SignalConnectionId connectionId) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for disconnectSignal");
    }
    const SignalLookupResult found = findSignalRecursive(instance.typeId(), signalName);
    if (!found) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Signal not found");
    }
    return found.signal->disconnect(adjustMutView(instance, found.baseOffset, found.declaringTypeId), connectionId);
}

cysokl::Status TypeRegistry::emitSignal(AnyView instance, std::string_view signalName,
                                        cysokl::Span<const Variant> args) const noexcept {
    if (!instance.isValid()) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Invalid instance for emitSignal");
    }
    const SignalLookupResult found = findSignalRecursive(instance.typeId(), signalName);
    if (!found) {
        return cysokl::Status(cysokl::ErrorCode::NotFound, "Signal not found");
    }
    return found.signal->emit(adjustView(instance, found.baseOffset, found.declaringTypeId), args);
}

#endif // CYSIGYR_WITH_SCRIPT_BINDINGS

} // namespace cysigyr
