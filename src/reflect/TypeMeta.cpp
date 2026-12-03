// CySigyr - TypeMeta.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/reflect/TypeMeta.h"

#include "cysokl/hash/Hash.h"

namespace cysigyr {

namespace {

/// nameHash == 0 means "not filled" (metadata never passed through TypeRegistry::registerType): fall back to
/// a plain string compare for those entries.
template <typename Member>
[[nodiscard]] bool matchesName(const Member& m, u64 nameHash, std::string_view name) noexcept {
    return (m.nameHash == nameHash || m.nameHash == 0) && m.name == name;
}

} // namespace

const FieldMeta* TypeMeta::findField(std::string_view name) const noexcept {
    return findFieldByNameHash(cysokl::xxh64(name), name);
}

const FieldMeta* TypeMeta::findFieldByNameHash(u64 nameHash, std::string_view name) const noexcept {
    for (const FieldMeta& f : fields) {
        if (matchesName(f, nameHash, name)) {
            return &f;
        }
    }
    return nullptr;
}

const FieldMeta* TypeMeta::findFieldById(FieldId fieldId) const noexcept {
    for (const FieldMeta& f : fields) {
        if (f.id == fieldId) {
            return &f;
        }
    }
    return nullptr;
}

#if CYSIGYR_WITH_SCRIPT_BINDINGS

const MethodMeta* TypeMeta::findMethod(std::string_view name) const noexcept {
    return findMethodByNameHash(cysokl::xxh64(name), name);
}

const MethodMeta* TypeMeta::findMethodByNameHash(u64 nameHash, std::string_view name) const noexcept {
    for (const MethodMeta& m : methods) {
        if (matchesName(m, nameHash, name)) {
            return &m;
        }
    }
    return nullptr;
}

const MethodMeta* TypeMeta::findMethodById(MethodId methodId) const noexcept {
    for (const MethodMeta& m : methods) {
        if (m.id == methodId) {
            return &m;
        }
    }
    return nullptr;
}

const SignalMeta* TypeMeta::findSignal(std::string_view name) const noexcept {
    return findSignalByNameHash(cysokl::xxh64(name), name);
}

const SignalMeta* TypeMeta::findSignalByNameHash(u64 nameHash, std::string_view name) const noexcept {
    for (const SignalMeta& s : signals) {
        if (matchesName(s, nameHash, name)) {
            return &s;
        }
    }
    return nullptr;
}

const SignalMeta* TypeMeta::findSignalById(SignalId signalId) const noexcept {
    for (const SignalMeta& s : signals) {
        if (s.id == signalId) {
            return &s;
        }
    }
    return nullptr;
}

#endif // CYSIGYR_WITH_SCRIPT_BINDINGS

AnyMutView TypeMeta::createInstance() const noexcept {
    if (!canCreate()) {
        return AnyMutView{};
    }
    void* ptr = factory.create();
    if (ptr == nullptr) {
        return AnyMutView{};
    }
    return AnyMutView::fromRaw(ptr, id);
}

void TypeMeta::destroyInstance(AnyMutView instance) const noexcept {
    if (instance.rawPtr() == nullptr || factory.destroy == nullptr) {
        return;
    }
    if (instance.typeId() == id) {
        factory.destroy(instance.rawPtr());
    }
}

} // namespace cysigyr
