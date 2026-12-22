// CySigyr - TypeRegistry.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/reflect/TypeRegistry.h"

#include "cysokl/diag/Assert.h"
#include "cysokl/hash/Hash.h"
#include "cysokl/hash/Name.h"

#include "../core/Trace.h"

#include <algorithm>
#include <atomic>
#include <iterator>
#include <mutex>
#include <string>
#include <utility>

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

/// Two members with one key, in declaration order, or two nullptr. An empty key is no key.
template <typename Member, typename KeyOf>
[[nodiscard]] std::pair<const Member*, const Member*> findTwins(const std::vector<Member>& members, KeyOf keyOf) {
    std::vector<const Member*> sorted;
    sorted.reserve(members.size());
    for (const Member& m : members) {
        sorted.push_back(&m);
    }
    using Key = decltype(keyOf(members.front()));
    std::stable_sort(sorted.begin(), sorted.end(),
                     [&](const Member* a, const Member* b) { return keyOf(*a) < keyOf(*b); });
    const auto twin = std::adjacent_find(sorted.begin(), sorted.end(), [&](const Member* a, const Member* b) {
        return keyOf(*a) == keyOf(*b) && keyOf(*a) != Key{};
    });
    return twin != sorted.end() ? std::pair{*twin, *std::next(twin)} : std::pair<const Member*, const Member*>{};
}

/// Refuses a description. cysokl::Status keeps no text of its own: the name table does, for the whole process.
[[nodiscard]] cysokl::Status refuseDescription(const std::string& message) {
    return cysokl::Status(cysokl::ErrorCode::InvalidArgument, cysokl::Name(message).c_str());
}

template <typename Member>
[[nodiscard]] cysokl::Status checkNames(const std::vector<Member>& members, std::string_view what,
                                        std::string_view advice, std::string_view typeName) {
    const Member* const first = findTwins(members, [](const Member& m) { return std::string_view(m.name); }).first;
    if (first == nullptr) {
        return cysokl::Status::success();
    }
    std::string message("Two ");
    message.append(what).append(" of ").append(typeName).append(" are named \"").append(first->name).append("\"");
    return refuseDescription(message.append(advice));
}

/// A name or a FieldId designates one member: lookups would find the first one only, whichever the caller meant.
[[nodiscard]] cysokl::Status checkMembers(const TypeMeta& meta) {
    CY_TRY(checkNames(meta.fields, "fields", "", meta.canonicalName));
    // Two names can also share an id by accident: it is 32 bits of their hash.
    const auto [first, second] = findTwins(meta.fields, [](const FieldMeta& f) { return f.id.value(); });
    if (first != nullptr) {
        std::string message("Fields \"");
        message.append(first->name).append("\" and \"").append(second->name).append("\" of ");
        message.append(meta.canonicalName).append(" have the same id (");
        message.append(std::to_string(first->id.value())).append("): give one of them another");
        return refuseDescription(message);
    }
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    CY_TRY(checkNames(meta.methods, "methods", " (each overload needs a name of its own)", meta.canonicalName));
    CY_TRY(checkNames(meta.signals, "signals", "", meta.canonicalName));
#endif
    return cysokl::Status::success();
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

/// A FlatMemberIndex as one part of the registry's lock sees it. A lookup result holds the TypeMeta that declares
/// the member: counted on the TypeMeta itself, that would be one counter for every thread. Each part has its own.
struct ShardIndex {
    /// A reference to a TypeMeta, on cache lines no other counter is on.
    struct Owner {
        std::shared_ptr<const TypeMeta> meta;
        byte padding[128 - sizeof(std::shared_ptr<const TypeMeta>)];
    };

    std::shared_ptr<const FlatMemberIndex> index;
    std::vector<std::shared_ptr<const TypeMeta>> owners; ///< As in `index`, each counted by an Owner of this part.

    explicit ShardIndex(std::shared_ptr<const FlatMemberIndex> shared) : index(std::move(shared)) {
        owners.reserve(index->owners.size());
        for (const std::shared_ptr<const TypeMeta>& meta : index->owners) {
            auto owner = std::make_shared<Owner>();
            owner->meta = meta;
            owners.emplace_back(std::move(owner), meta.get());
        }
    }
};

struct ShardIndexes {
    std::unordered_map<TypeId, ShardIndex> byType;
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
[[nodiscard]] ResultT flatResult(const detail::ShardIndex& idx, const detail::FlatEntry<MemberT>* e) noexcept {
    if (e == nullptr) {
        return ResultT{};
    }
    // Copying the owner shared_ptr under the lock keeps the declaring TypeMeta alive after the lock is released.
    return ResultT{e->member, e->offset, e->declaringTypeId, idx.owners[e->owner]};
}

/// The part of every registry's lock the calling thread reads through: threads take them in turn.
[[nodiscard]] usize threadShard(usize shardCount) noexcept {
    constinit static std::atomic<u32> gNextThread{0};
    constexpr u32 kNone = ~u32{0};
    constinit thread_local u32 index = kNone;
    if (index == kNone) {
        index = gNextThread.fetch_add(1, std::memory_order_relaxed) % 0x8000'0000u;
    }
    return index % shardCount;
}

} // namespace

class TypeRegistry::ReadLock {
public:
    explicit ReadLock(const TypeRegistry& registry) noexcept : lock_(registry.shards_[threadShard(kLockShards)].mutex) {}

private:
    std::shared_lock<std::shared_mutex> lock_;
};

class TypeRegistry::WriteLock {
public:
    explicit WriteLock(const TypeRegistry& registry) noexcept : registry_(registry) {
        for (detail::RegistryLockShard& shard : registry_.shards_) {
            shard.mutex.lock();
        }
    }
    ~WriteLock() {
        for (detail::RegistryLockShard& shard : registry_.shards_) {
            shard.mutex.unlock();
        }
    }
    CY_NON_COPYABLE_NON_MOVABLE(WriteLock);

private:
    const TypeRegistry& registry_;
};

class TypeRegistry::StaleIndexes {
public:
    /// Caller holds the WriteLock, and declared this object before it. Allocates nothing.
    void take(TypeRegistry& registry) noexcept {
        for (usize i = 0; i < kLockShards; ++i) {
            shards_[i].swap(registry.shards_[i].indexes);
        }
        shared_.swap(registry.flatIndex_);
    }

private:
    std::shared_ptr<detail::ShardIndexes> shards_[kLockShards];
    decltype(TypeRegistry::flatIndex_) shared_;
};

template <typename Fn>
auto TypeRegistry::withFlatIndex(TypeId typeId, Fn&& fn) const noexcept {
    detail::RegistryLockShard& shard = shards_[threadShard(kLockShards)];
    const auto cached = [&]() noexcept -> const detail::ShardIndex* {
        if (shard.indexes == nullptr) {
            return nullptr;
        }
        const auto it = shard.indexes->byType.find(typeId);
        return it != shard.indexes->byType.end() ? &it->second : nullptr;
    };
    {
        std::shared_lock lock(shard.mutex);
        if (const detail::ShardIndex* const idx = cached()) {
            return fn(idx);
        }
        if (types_.find(typeId) == types_.end()) {
            return fn(static_cast<const detail::ShardIndex*>(nullptr));
        }
    }
    // Miss (once per type and per part of the lock, until the next registration change): only this part is taken
    // exclusively, the threads that read through another one go on. No writer can be in: it needs every part.
    std::unique_lock lock(shard.mutex);
    const detail::ShardIndex* idx = cached();
    if (idx == nullptr && types_.find(typeId) != types_.end()) {
        try {
            std::shared_ptr<const detail::FlatMemberIndex> shared;
            {
                std::lock_guard indexLock(flatIndexMutex_);
                if (const auto it = flatIndex_.find(typeId); it != flatIndex_.end()) {
                    shared = it->second;
                } else {
                    auto built = std::make_shared<detail::FlatMemberIndex>();
                    flattenInto(types_, typeId, 0, 0, *built);
                    shared = std::move(built);
                    flatIndex_.emplace(typeId, shared);
                }
            }
            if (shard.indexes == nullptr) {
                shard.indexes = std::make_shared<detail::ShardIndexes>();
            }
            idx = &shard.indexes->byType.try_emplace(typeId, std::move(shared)).first->second;
        } catch (...) {
            idx = nullptr; // Out of memory: callers fall back to the recursive search.
        }
    }
    return fn(idx);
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
#if CYSIGYR_DETAIL_TRACE_ON
    for (const std::string& line : fieldIdCollisions()) {
        CYSIGYR_TRACE_LOG(Warning, "CySigyr/Registry", line.c_str());
    }
#endif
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
    const WriteLock lock(*this);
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
    CY_TRY(checkMembers(meta));
    fillNameHashes(meta);
    auto owned = std::make_shared<const TypeMeta>(std::move(meta));

    StaleIndexes stale; // destroyed after the lock is released
    const WriteLock lock(*this);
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
    stale.take(*this); // a new type can be a base of an already indexed type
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
    CY_TRY(checkNames(meta.entries, "values", "", meta.canonicalName));
    auto owned = std::make_shared<const EnumMeta>(std::move(meta));

    const WriteLock lock(*this);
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
    StaleIndexes stale;
    ModuleId removedOwner{};
    std::vector<IModuleLifecycleListener*> listenersSnapshot;
    {
        const WriteLock lock(*this);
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
            stale.take(*this);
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
    StaleIndexes stale;
    {
        const WriteLock lock(*this);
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
            stale.take(*this);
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
    const WriteLock lock(*this);
    if (std::find(listeners_.begin(), listeners_.end(), listener) == listeners_.end()) {
        listeners_.push_back(listener);
    }
}

void TypeRegistry::removeModuleListener(IModuleLifecycleListener* listener) {
    if (listener == nullptr) {
        return;
    }
    const WriteLock lock(*this);
    listeners_.erase(std::remove(listeners_.begin(), listeners_.end(), listener), listeners_.end());
}

void TypeRegistry::clear() {
    CYSIGYR_TRACE_SCOPE("CySigyr/Registry/Clear");
    TypeMap doomedTypes;
    std::unordered_map<TypeId, std::shared_ptr<const EnumMeta>> doomedEnums;
    std::vector<IModuleLifecycleListener*> listenersSnapshot;
    StaleIndexes stale;
    {
        const WriteLock lock(*this);
        doomedTypes.swap(types_);
        stale.take(*this);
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
    const ReadLock lock(*this);
    return staticRegistrationFailures_;
}

void TypeRegistry::recordStaticRegistrationFailure(std::string_view canonicalName, const cysokl::Status& status) {
    std::string entry(canonicalName);
    entry += ": ";
    entry += status.message();
    CYSIGYR_TRACE_LOG(Warning, "CySigyr/Registry", entry.c_str());
    const WriteLock lock(*this);
    staticRegistrationFailures_.push_back(std::move(entry));
}

const TypeMeta* TypeRegistry::findType(TypeId id) const noexcept {
    if (!id.isValid()) {
        return nullptr;
    }
    const ReadLock lock(*this);
    const auto it = types_.find(id);
    return it != types_.end() ? it->second.get() : nullptr;
}

const TypeMeta* TypeRegistry::findType(std::string_view canonicalName) const noexcept {
    const TypeId id = TypeId::fromName(canonicalName);
    if (!id.isValid()) {
        return nullptr;
    }
    const ReadLock lock(*this);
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
    const ReadLock lock(*this);
    const auto it = types_.find(id);
    return it != types_.end() ? it->second : nullptr;
}

const EnumMeta* TypeRegistry::findEnum(TypeId id) const noexcept {
    if (!id.isValid()) {
        return nullptr;
    }
    const ReadLock lock(*this);
    const auto it = enums_.find(id);
    return it != enums_.end() ? it->second.get() : nullptr;
}

const EnumMeta* TypeRegistry::findEnum(std::string_view canonicalName) const noexcept {
    const TypeId id = TypeId::fromName(canonicalName);
    if (!id.isValid()) {
        return nullptr;
    }
    const ReadLock lock(*this);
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
    const ReadLock lock(*this);
    const auto it = enums_.find(id);
    return it != enums_.end() ? it->second : nullptr;
}

usize TypeRegistry::typeCount() const noexcept {
    const ReadLock lock(*this);
    return types_.size();
}

u64 TypeRegistry::generation() const noexcept { return generation_.load(std::memory_order_acquire); }

usize TypeRegistry::enumCount() const noexcept {
    const ReadLock lock(*this);
    return enums_.size();
}

std::vector<const TypeMeta*> TypeRegistry::allTypesSorted() const {
    std::vector<const TypeMeta*> out;
    {
        const ReadLock lock(*this);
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
        const ReadLock lock(*this);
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
        const ReadLock lock(*this);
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
        const ReadLock lock(*this);
        out.reserve(enums_.size());
        for (const auto& [id, ptr] : enums_) {
            out.push_back(ptr);
        }
    }
    return sortedByName(std::move(out));
}

namespace {

/// Finds the fields an id does not reach from one type (TypeRegistry::fieldIdCollisions).
struct FieldIdScan {
    struct Reached {
        const TypeMeta* type;
        const FieldMeta* field;
        usize branch;
    };

    const std::unordered_map<TypeId, const TypeMeta*>& types;
    std::vector<std::string>& lines;
    const TypeMeta& from;
    std::unordered_map<u32, Reached> firstOfId{};

    /// Same order as a lookup: own fields, then each base. `branch`: 0 for the type's own fields, then one per direct
    /// base. What collides inside one branch is said when that base is scanned.
    void visit(const TypeMeta& type, usize branch, u32 depth) {
        for (const FieldMeta& field : type.fields) {
            const auto [it, isFirst] = firstOfId.try_emplace(field.id.value(), Reached{&type, &field, branch});
            const Reached& first = it->second;
            if (isFirst || !field.id.isValid() || first.branch == branch || first.field->name == field.name) {
                continue;
            }
            std::string line("Field \"");
            line.append(field.name).append("\" of ").append(type.canonicalName);
            line.append(" cannot be reached by id from ").append(from.canonicalName).append(": field \"");
            line.append(first.field->name).append("\" of ").append(first.type->canonicalName);
            lines.push_back(line.append(" has the same id (").append(std::to_string(field.id.value())).append(")"));
        }
        if (depth >= kMaxInheritanceDepth) {
            return;
        }
        for (usize i = 0; i < type.bases.size(); ++i) {
            if (const auto base = types.find(type.bases[i].baseTypeId); base != types.end()) {
                visit(*base->second, depth == 0 ? i + 1 : branch, depth + 1);
            }
        }
    }
};

} // namespace

std::vector<std::string> TypeRegistry::fieldIdCollisions() const {
    const auto snapshot = typesSnapshotSorted();
    std::unordered_map<TypeId, const TypeMeta*> types;
    types.reserve(snapshot.size());
    for (const auto& type : snapshot) {
        types.emplace(type->id, type.get());
    }
    std::vector<std::string> lines;
    for (const auto& type : snapshot) {
        if (!type->bases.empty()) {
            FieldIdScan{types, lines, *type}.visit(*type, 0, 0);
        }
    }
    return lines;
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
    return withFlatIndex(derived, [&](const detail::ShardIndex* idx) noexcept -> bool {
        if (idx == nullptr) {
            return computeBaseOffsetLocked(types_, derived, base, 0, outOffset, 0);
        }
        for (const auto& [ancestor, offset] : idx->index->ancestors) {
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
    return withFlatIndex(typeId, [&](const detail::ShardIndex* idx) noexcept {
        if (idx != nullptr && !idx->index->fields.nameCollision) {
            return flatResult<FieldLookupResult>(*idx, idx->index->fields.findByName(hash, fieldName));
        }
        return lookupLocked<FieldLookupResult, FieldMeta>(
            types_, typeId, [&](const TypeMeta& t) noexcept { return t.findFieldByNameHash(hash, fieldName); });
    });
}

FieldLookupResult TypeRegistry::findFieldByIdRecursive(TypeId typeId, FieldId fieldId) const noexcept {
    return withFlatIndex(typeId, [&](const detail::ShardIndex* idx) noexcept {
        if (idx != nullptr) {
            return flatResult<FieldLookupResult>(*idx, idx->index->fields.findById(fieldId.value()));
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
    return withFlatIndex(typeId, [&](const detail::ShardIndex* idx) noexcept {
        if (idx != nullptr && !idx->index->methods.nameCollision) {
            return flatResult<MethodLookupResult>(*idx, idx->index->methods.findByName(hash, methodName));
        }
        return lookupLocked<MethodLookupResult, MethodMeta>(
            types_, typeId, [&](const TypeMeta& t) noexcept { return t.findMethodByNameHash(hash, methodName); });
    });
}

MethodLookupResult TypeRegistry::findMethodByIdRecursive(TypeId typeId, MethodId methodId) const noexcept {
    return withFlatIndex(typeId, [&](const detail::ShardIndex* idx) noexcept {
        if (idx != nullptr) {
            return flatResult<MethodLookupResult>(*idx, idx->index->methods.findById(methodId.value()));
        }
        return lookupLocked<MethodLookupResult, MethodMeta>(
            types_, typeId, [&](const TypeMeta& t) noexcept { return t.findMethodById(methodId); });
    });
}

SignalLookupResult TypeRegistry::findSignalRecursive(TypeId typeId, std::string_view signalName) const noexcept {
    const u64 hash = cysokl::xxh64(signalName);
    return withFlatIndex(typeId, [&](const detail::ShardIndex* idx) noexcept {
        if (idx != nullptr && !idx->index->signals.nameCollision) {
            return flatResult<SignalLookupResult>(*idx, idx->index->signals.findByName(hash, signalName));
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
