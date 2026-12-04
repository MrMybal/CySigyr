// CySigyr - TypeMeta.h
// Runtime struct/class metadata: size/align, base classes with pointer offsets, factory ops,
// fields, methods, signals, and compile-out granular metadata.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Config.h"
#include "cysigyr/core/AnyView.h"
#include "cysigyr/core/Attributes.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Version.h"
#include "cysigyr/reflect/FieldMeta.h"
#include "cysigyr/reflect/MethodMeta.h"
#include "cysigyr/reflect/SignalMeta.h"
#include "cysokl/containers/SmallVector.h"

#include <string>
#include <string_view>
#include <vector>

namespace cysigyr {

struct BaseClassMeta {
    TypeId baseTypeId{};
    isize pointerOffset = 0; ///< Byte delta from derived* to base* (supports multiple inheritance).
};

struct TypeFactoryOps {
    using CreateFn = void* (*)() noexcept;
    using DestroyFn = void (*)(void* instance) noexcept;
    using ConstructInPlaceFn = void (*)(void* memory) noexcept;
    using DestructInPlaceFn = void (*)(void* instance) noexcept;
    using CopyInPlaceFn = void (*)(void* dst, const void* src) noexcept;

    CreateFn create = nullptr;
    DestroyFn destroy = nullptr;
    ConstructInPlaceFn constructInPlace = nullptr;
    DestructInPlaceFn destructInPlace = nullptr;
    CopyInPlaceFn copyInPlace = nullptr;
};

struct TypeMeta {
    TypeId id{};
    ModuleId moduleId = kDefaultModuleId;
    std::string canonicalName;
    usize size = 0;
    usize alignment = 0;
    bool isTriviallyCopyable = false;
    bool isTriviallyDestructible = false;
    bool isAbstract = false;
    TypeFlags flags = TypeFlags::None;

    cysokl::SmallVector<BaseClassMeta, 4> bases;
    TypeFactoryOps factory{};
    std::vector<FieldMeta> fields;
    /// Synthetic container types (TypeFlags::Sequence / TypeFlags::Map): element / keyed access.
    const SequenceOps* sequence = nullptr;
    const MapOps* map = nullptr;
    /// Copy / move an instance into a Variant (nullptr when the type is not copy-constructible).
    const BoxingOps* boxing = nullptr;

#if CYSIGYR_WITH_SCRIPT_BINDINGS
    std::vector<MethodMeta> methods;
    std::vector<SignalMeta> signals;
    ScriptAttributeSet scriptAttributes{}; ///< Script-facing attributes (script.name, script.library, ...).
#endif

#if CYSIGYR_WITH_EDITOR_META
    EditorMeta editor{};
    AttributeSet attributes{};
#endif

    [[nodiscard]] CYSIGYR_API const FieldMeta* findField(std::string_view name) const noexcept;
    [[nodiscard]] CYSIGYR_API const FieldMeta* findFieldById(FieldId fieldId) const noexcept;
    /// Lookup with a precomputed `cysokl::xxh64(name)`: integer compare first, string compare only on hash match.
    [[nodiscard]] CYSIGYR_API const FieldMeta* findFieldByNameHash(u64 nameHash, std::string_view name) const noexcept;

#if CYSIGYR_WITH_SCRIPT_BINDINGS
    [[nodiscard]] CYSIGYR_API const MethodMeta* findMethod(std::string_view name) const noexcept;
    [[nodiscard]] CYSIGYR_API const MethodMeta* findMethodById(MethodId methodId) const noexcept;
    [[nodiscard]] CYSIGYR_API const MethodMeta* findMethodByNameHash(u64 nameHash,
                                                                     std::string_view name) const noexcept;
    [[nodiscard]] CYSIGYR_API const SignalMeta* findSignal(std::string_view name) const noexcept;
    [[nodiscard]] CYSIGYR_API const SignalMeta* findSignalById(SignalId signalId) const noexcept;
    [[nodiscard]] CYSIGYR_API const SignalMeta* findSignalByNameHash(u64 nameHash,
                                                                     std::string_view name) const noexcept;
#endif

    [[nodiscard]] bool canCreate() const noexcept { return factory.create != nullptr && factory.destroy != nullptr; }

    /// Copy of `instance` in a Variant tagged with this type (Void when the type has no boxing or the view is not
    /// of this type).
    [[nodiscard]] Variant boxCopy(AnyView instance) const noexcept {
        if (boxing == nullptr || boxing->copy == nullptr || !instance.isValid() || instance.typeId() != id) {
            return Variant{};
        }
        return boxing->copy(instance.rawPtr(), id);
    }

    /// Moves `instance` into a Variant (it is left moved-from). Void when not supported.
    [[nodiscard]] Variant boxMove(AnyMutView instance) const noexcept {
        if (boxing == nullptr || boxing->move == nullptr || !instance.isValid() || instance.typeId() != id) {
            return Variant{};
        }
        return boxing->move(instance.rawPtr(), id);
    }

    /// Allocates and default-constructs an instance of this type (must be released via destroyInstance).
    [[nodiscard]] CYSIGYR_API AnyMutView createInstance() const noexcept;

    /// Destroys and frees an instance previously created with createInstance().
    CYSIGYR_API void destroyInstance(AnyMutView instance) const noexcept;
};

} // namespace cysigyr
