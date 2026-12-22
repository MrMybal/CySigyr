// CySigyr - StaticDeclarationRegression.cpp
// CYSIGYR_REFLECT declarations fill nothing before main():
//   - nothing is allocated before main (operator new counter) and no registry exists then;
//   - registerStaticDeclarations() applies them sorted by name then module id (a duplicate keeps the lower id);
//   - a registry destroyed then recreated gets its types back, and nothing stays allocated after it;
//   - a module removed then re-added gets its types back; clear() makes everything registrable again;
//   - a declaration constructed while a global registry is installed registers at once and leaves on destruction.
//
// Deliberately not using CYSIGYR_TEST: its auto-registration allocates before main. Tests are called from main.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>

// ---------------------------------------------------------------------------------------------------
// Allocation counters: every global operator new / delete of this executable goes through here.
// ---------------------------------------------------------------------------------------------------
namespace {
constinit std::atomic<long long> gNews{0};
constinit std::atomic<long long> gDeletes{0};

void* countedNew(std::size_t size) noexcept {
    gNews.fetch_add(1, std::memory_order_relaxed);
    return std::malloc(size != 0 ? size : 1);
}

void countedDelete(void* p) noexcept {
    if (p != nullptr) {
        gDeletes.fetch_add(1, std::memory_order_relaxed);
        std::free(p);
    }
}

[[nodiscard]] long long liveAllocations() noexcept {
    return gNews.load(std::memory_order_relaxed) - gDeletes.load(std::memory_order_relaxed);
}

// The replacement above reaches every module of the process, except on Windows with CySigyr as a DLL: there the
// DLL keeps its own operator new / delete, so blocks it allocates or frees are not counted and the live count
// cannot be compared. The static build (and the Linux shared build) check what is left after a registry.
#if defined(_WIN32) && defined(CYSIGYR_SHARED)
constexpr bool kCountsEveryModule = false;
#else
constexpr bool kCountsEveryModule = true;
#endif

[[nodiscard]] bool nothingLeftSince(long long liveBefore) noexcept {
    return !kCountsEveryModule || liveAllocations() == liveBefore;
}
} // namespace

void* operator new(std::size_t size) {
    if (void* p = countedNew(size)) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return countedNew(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return countedNew(size); }
void operator delete(void* p) noexcept { countedDelete(p); }
void operator delete[](void* p) noexcept { countedDelete(p); }
void operator delete(void* p, std::size_t) noexcept { countedDelete(p); }
void operator delete[](void* p, std::size_t) noexcept { countedDelete(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { countedDelete(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { countedDelete(p); }

using namespace cysigyr;

namespace {

constexpr const char* kModuleA = "decl.moduleA";
constexpr const char* kModuleB = "decl.moduleB";

struct DeclAlpha {
    i32 a = 1;
};

struct DeclBeta {
    f32 b = 2.0f;
    std::string label = "beta";
};

enum class DeclColor : i32 {
    Red = 0,
    Green = 1,
};

/// Two C++ types declared under one canonical name by two modules: one of them is refused.
struct DeclDupFromA {
    i32 fromA = 10;
};

struct DeclDupFromB {
    i32 fromB = 20;
};

/// Declared at run time only (like a module loaded while the host runs).
struct DeclRuntime {
    i32 r = 3;
};

} // namespace

CYSIGYR_REFLECT_IN_MODULE(ModuleId::fromName(kModuleA), DeclAlpha, "decl.Alpha") {
    type.field<&DeclAlpha::a>("a");
}

CYSIGYR_REFLECT_IN_MODULE(ModuleId::fromName(kModuleB), DeclBeta, "decl.Beta") {
    type.field<&DeclBeta::b>("b");
    type.field<&DeclBeta::label>("label");
}

CYSIGYR_REFLECT_ENUM_IN_MODULE(ModuleId::fromName(kModuleA), DeclColor, "decl.Color") {
    enumType.value("Red", DeclColor::Red).value("Green", DeclColor::Green);
}

// Declared B first in the file: the registration order must not depend on it.
CYSIGYR_REFLECT_IN_MODULE(ModuleId::fromName(kModuleB), DeclDupFromB, "decl.Dup") {
    type.field<&DeclDupFromB::fromB>("fromB");
}

CYSIGYR_REFLECT_IN_MODULE(ModuleId::fromName(kModuleA), DeclDupFromA, "decl.Dup") {
    type.field<&DeclDupFromA::fromA>("fromA");
}

CYSIGYR_DECLARE_TYPE_NAME(DeclRuntime, "decl.Runtime");

namespace {

constexpr usize kDeclarations = 5; // Alpha, Beta, Color, Dup (A), Dup (B)

// Taken at the very top of main(), before anything else runs.
long long gNewsBeforeMain = -1;
bool gRegistryBeforeMain = true;
usize gDeclarationsBeforeMain = 0;

[[nodiscard]] bool lowerIsA() noexcept {
    return ModuleId::fromName(kModuleA).value() < ModuleId::fromName(kModuleB).value();
}

/// Checks the full expected content of `registry` after registerStaticDeclarations().
void checkContent(const TypeRegistry& registry) {
    CYSIGYR_CHECK(registry.findType("decl.Alpha") != nullptr);
    CYSIGYR_CHECK(registry.findType("decl.Beta") != nullptr);
    CYSIGYR_CHECK(registry.findEnum("decl.Color") != nullptr);
    const TypeMeta* dup = registry.findType("decl.Dup");
    CYSIGYR_REQUIRE(dup != nullptr);
    const bool aWins = lowerIsA();
    CYSIGYR_CHECK(dup->moduleId == ModuleId::fromName(aWins ? kModuleA : kModuleB));
    CYSIGYR_CHECK(dup->findField(aWins ? "fromA" : "fromB") != nullptr);
    CYSIGYR_CHECK(dup->findField(aWins ? "fromB" : "fromA") == nullptr);
    CYSIGYR_CHECK(registry.typeCount() == 3);
    CYSIGYR_CHECK(registry.enumCount() == 1);
    const auto refused = registry.staticRegistrationFailures();
    CYSIGYR_CHECK(refused.size() == 1);
    CYSIGYR_CHECK(!refused.empty() && refused.front().rfind("decl.Dup:", 0) == 0);
}

void NothingHappensBeforeMain() {
    CYSIGYR_CHECK(gNewsBeforeMain == 0);
    CYSIGYR_CHECK(!gRegistryBeforeMain);
    CYSIGYR_CHECK(gDeclarationsBeforeMain == kDeclarations);
}

void RegistrationIsSortedAndDuplicateKeepsLowerModule() {
    const GlobalRegistryScope scope;
    checkContent(scope.registry());
    // A second call finds nothing left to register (the refused duplicate is not retried here).
    CYSIGYR_CHECK(TypeRegistry::global().registerStaticDeclarations() == 0);
    CYSIGYR_CHECK(scope.registry().staticRegistrationFailures().size() == 1);
}

void RegistryDestroyedThenRecreated() {
    const long long liveBefore = liveAllocations();
    {
        const GlobalRegistryScope first;
        checkContent(first.registry());
    }
    CYSIGYR_CHECK(TypeRegistry::installedGlobal() == nullptr);
    CYSIGYR_CHECK(nothingLeftSince(liveBefore)); // nothing left behind by the destroyed registry
    {
        const GlobalRegistryScope second;
        checkContent(second.registry()); // the types come back
    }
    CYSIGYR_CHECK(TypeRegistry::installedGlobal() == nullptr);
    CYSIGYR_CHECK(nothingLeftSince(liveBefore));

    // A local (not installed) registry can take the declarations too, and gives them back when destroyed.
    {
        TypeRegistry local;
        CYSIGYR_CHECK(local.registerStaticDeclarations() == kDeclarations - 1);
        checkContent(local);
    }
    CYSIGYR_CHECK(nothingLeftSince(liveBefore));
}

void ModuleRemovedThenReadded() {
    GlobalRegistryScope scope;
    TypeRegistry& registry = scope.registry();
    const ModuleId moduleA = ModuleId::fromName(kModuleA);
    const ModuleId moduleB = ModuleId::fromName(kModuleB);
    const ModuleId winner = lowerIsA() ? moduleA : moduleB;
    const ModuleId loser = lowerIsA() ? moduleB : moduleA;

    // Removing the losing module: its own types go; its refused duplicate stays refused (the winner still holds
    // the name), so re-adding it brings back exactly its own types.
    const usize loserTypes = registry.unregisterModule(loser);
    CYSIGYR_CHECK(loserTypes >= 1);
    CYSIGYR_CHECK(registry.findType("decl.Dup") != nullptr);
    CYSIGYR_CHECK(registry.registerStaticDeclarations() == loserTypes);
    CYSIGYR_CHECK(registry.typeCount() == 3 && registry.enumCount() == 1);

    // Removing the winning module frees the name: the other module's duplicate, refused until now, takes it at
    // once. Re-adding the winner brings back its other types; its own duplicate is the refused one now.
    const usize winnerTypes = registry.unregisterModule(winner);
    CYSIGYR_CHECK(winnerTypes >= 2);
    const TypeMeta* dup = registry.findType("decl.Dup");
    CYSIGYR_REQUIRE(dup != nullptr);
    CYSIGYR_CHECK(dup->moduleId == loser);
    CYSIGYR_CHECK(registry.staticRegistrationFailures().empty());
    CYSIGYR_CHECK(registry.registerStaticDeclarations() == winnerTypes - 1);
    dup = registry.findType("decl.Dup");
    CYSIGYR_REQUIRE(dup != nullptr);
    CYSIGYR_CHECK(dup->moduleId == loser);
    CYSIGYR_CHECK(registry.staticRegistrationFailures().size() == 1);
    CYSIGYR_CHECK(registry.typeCount() == 3 && registry.enumCount() == 1);

    // clear() empties the registry and its failure list, and makes every declaration registrable again.
    registry.clear();
    CYSIGYR_CHECK(registry.typeCount() == 0 && registry.enumCount() == 0);
    CYSIGYR_CHECK(registry.staticRegistrationFailures().empty());
    CYSIGYR_CHECK(registry.registerStaticDeclarations() == kDeclarations - 1);
    checkContent(registry);
}

void SingleTypeUnregisteredIsRegistrableAgain() {
    GlobalRegistryScope scope;
    TypeRegistry& registry = scope.registry();
    CYSIGYR_CHECK(registry.unregisterType(TypeId::fromName("decl.Alpha")));
    CYSIGYR_CHECK(registry.findType("decl.Alpha") == nullptr);
    CYSIGYR_CHECK(registry.registerStaticDeclarations() == 1);
    CYSIGYR_CHECK(registry.findType("decl.Alpha") != nullptr);
}

void describeRuntime(TypeBuilder<DeclRuntime>& type) { type.field<&DeclRuntime::r>("r"); }

void RuntimeDeclarationRegistersAtOnce() {
    const usize before = TypeRegistry::staticDeclarationCount();
    const ModuleId moduleA = ModuleId::fromName(kModuleA);
    {
        // No registry installed: the declaration only links itself; a registry made later picks it up.
        detail::StaticTypeRegistrar<DeclRuntime> pending(moduleA, "decl.Runtime", &describeRuntime);
        CYSIGYR_CHECK(TypeRegistry::staticDeclarationCount() == before + 1);
        CYSIGYR_CHECK(pending.registeredIn == nullptr && pending.refusedBy == nullptr);
        GlobalRegistryScope scope;
        CYSIGYR_CHECK(pending.registeredIn == &scope.registry());
        CYSIGYR_CHECK(scope.registry().findType("decl.Runtime") != nullptr);
    } // the registry goes first (declared last), then the declaration: nothing dangles
    CYSIGYR_CHECK(TypeRegistry::staticDeclarationCount() == before);
    {
        GlobalRegistryScope scope;
        {
            // A module loaded while a global registry is installed: registered at once.
            detail::StaticTypeRegistrar<DeclRuntime> loaded(moduleA, "decl.Runtime", &describeRuntime);
            CYSIGYR_CHECK(loaded.registeredIn == &scope.registry());
            const TypeMeta* meta = scope.registry().findType("decl.Runtime");
            CYSIGYR_REQUIRE(meta != nullptr);
            CYSIGYR_CHECK(meta->findField("r") != nullptr);
        }
        // ...and unloading it takes its type out of the registry.
        CYSIGYR_CHECK(scope.registry().findType("decl.Runtime") == nullptr);
        checkContent(scope.registry());
    }
    CYSIGYR_CHECK(TypeRegistry::staticDeclarationCount() == before);
}

} // namespace

int main() {
    gNewsBeforeMain = gNews.load(std::memory_order_relaxed);
    gRegistryBeforeMain = TypeRegistry::installedGlobal() != nullptr;
    gDeclarationsBeforeMain = TypeRegistry::staticDeclarationCount();

    std::printf("[suite] CySigyr.StaticDeclarationRegression\n");
    struct Case {
        const char* name;
        void (*fn)();
    };
    const Case cases[] = {
        {"NothingHappensBeforeMain", &NothingHappensBeforeMain},
        {"RegistrationIsSortedAndDuplicateKeepsLowerModule", &RegistrationIsSortedAndDuplicateKeepsLowerModule},
        {"RegistryDestroyedThenRecreated", &RegistryDestroyedThenRecreated},
        {"ModuleRemovedThenReadded", &ModuleRemovedThenReadded},
        {"SingleTypeUnregisteredIsRegistrableAgain", &SingleTypeUnregisteredIsRegistrableAgain},
        {"RuntimeDeclarationRegistersAtOnce", &RuntimeDeclarationRegistersAtOnce},
    };
    int failed = 0;
    for (const Case& c : cases) {
        const int before = cysigyr::test::failureCount();
        c.fn();
        if (cysigyr::test::failureCount() != before) {
            ++failed;
            std::fprintf(stderr, "  [FAILED] %s\n", c.name);
        }
    }
    CYSIGYR_CHECK(TypeRegistry::installedGlobal() == nullptr);
    std::printf("[suite] CySigyr.StaticDeclarationRegression: %d failed\n", failed);
    return failed == 0 && cysigyr::test::failureCount() == 0 ? 0 : 1;
}
