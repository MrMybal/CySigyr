// CySigyr - FieldMeta.h
// Runtime field/property metadata: FieldId, byte offset, getter/setter thunks, flags,
// default value, and compile-out granular EditorMeta / SerializationMeta.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Config.h"
#include "cysigyr/core/AnyView.h"
#include "cysigyr/core/Attributes.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysigyr/core/Version.h"
#include "cysokl/types/Status.h"

#include <string>

namespace cysigyr {

/// Element access for a sequence field (cysokl::Vector<T>), so that a host can read and write it element by
/// element (as text, for instance): each element is a typed, zero-copy view. One constant instance per
/// sequence type (static storage, never freed).
struct SequenceOps {
    TypeId elementTypeId{};
    usize (*size)(const void* sequence) noexcept = nullptr;
    /// nullptr when `index` is out of range.
    void* (*element)(void* sequence, usize index) noexcept = nullptr;
    const void* (*constElement)(const void* sequence, usize index) noexcept = nullptr;
    /// Grows with default-constructed elements or shrinks. nullptr when the element is not default-constructible.
    cysokl::Status (*resize)(void* sequence, usize count) noexcept = nullptr;

    /// Typed view of element `index` of `sequence` (a view of the sequence itself, e.g. FieldMeta::view or
    /// TypeRegistry::fieldView). Invalid when out of range.
    [[nodiscard]] AnyView at(AnyView sequence, usize index) const noexcept {
        const void* p = sequence.isValid() ? constElement(sequence.rawPtr(), index) : nullptr;
        return p != nullptr ? AnyView::fromRaw(p, elementTypeId) : AnyView{};
    }
    [[nodiscard]] AnyMutView at(AnyMutView sequence, usize index) const noexcept {
        void* p = sequence.isValid() ? element(sequence.rawPtr(), index) : nullptr;
        return p != nullptr ? AnyMutView::fromRaw(p, elementTypeId) : AnyMutView{};
    }
    [[nodiscard]] usize count(AnyView sequence) const noexcept {
        return sequence.isValid() ? size(sequence.rawPtr()) : 0;
    }
};

struct FieldMeta {
    static constexpr usize kInvalidOffset = ~usize{0};

    using GetterFn = cysokl::Result<Variant> (*)(AnyView instance) noexcept;
    using SetterFn = cysokl::Status (*)(AnyMutView instance, const Variant& value) noexcept;

    std::string name;
    u64 nameHash = 0; ///< XXH64 of `name` (filled by TypeRegistry::registerType) for integer-compare lookups.
    FieldId id{};
    TypeId typeId{};
    TypeId ownerTypeId{};
    /// Byte offset of the field inside an instance of the owner type. Recorded for every field that is not
    /// reached through a virtual base (standard-layout or not: bases with fields, a vtable, std::string members).
    usize offset = kInvalidOffset;
    usize size = 0;
    usize alignment = 0;
    FieldFlags flags = FieldFlags::None;
    bool isConstMember = false; ///< Declared `const`: never written, not even through a mutable view.
    const SequenceOps* sequence = nullptr; ///< Set for cysokl::Vector<T> fields: element-by-element access.
    Variant defaultValue{};
    GetterFn getter = nullptr;
    SetterFn setter = nullptr;

#if CYSIGYR_WITH_EDITOR_META
    EditorMeta editor{};
    AttributeSet attributes{};
#endif

#if CYSIGYR_WITH_SERIALIZATION_META
    SerializationMeta serialization{};
#endif

    [[nodiscard]] constexpr bool hasDirectOffset() const noexcept { return offset != kInvalidOffset; }

    [[nodiscard]] constexpr bool isReadOnly() const noexcept {
        return cysokl::hasAny(flags, FieldFlags::ReadOnly) || setter == nullptr;
    }

    [[nodiscard]] void* rawPtr(void* instance) const noexcept {
        if (instance == nullptr || !hasDirectOffset()) {
            return nullptr;
        }
        return static_cast<byte*>(instance) + offset;
    }

    [[nodiscard]] const void* rawPtr(const void* instance) const noexcept {
        if (instance == nullptr || !hasDirectOffset()) {
            return nullptr;
        }
        return static_cast<const byte*>(instance) + offset;
    }

    /// Zero-copy typed view of this field inside `instance`: no copy and no allocation, whatever the field's
    /// size. Invalid (default view) when the field has no direct offset (reached through a virtual base) or when
    /// `instance` is not of the owner type. Use TypeRegistry::fieldView for inherited fields and dotted paths.
    [[nodiscard]] AnyView view(AnyView instance) const noexcept {
        if (!instance.isValid() || !hasDirectOffset() || (ownerTypeId.isValid() && instance.typeId() != ownerTypeId)) {
            return {};
        }
        return AnyView::fromRaw(static_cast<const byte*>(instance.rawPtr()) + offset, typeId);
    }

    /// Mutable counterpart of view(AnyView). Also invalid for a `const` member. Writing through the view is raw
    /// access: the ReadOnly policy flag is enforced by set() / TypeRegistry::setField, not here.
    [[nodiscard]] AnyMutView view(AnyMutView instance) const noexcept {
        if (isConstMember || !instance.isValid() || !hasDirectOffset() ||
            (ownerTypeId.isValid() && instance.typeId() != ownerTypeId)) {
            return {};
        }
        return AnyMutView::fromRaw(static_cast<byte*>(instance.rawPtr()) + offset, typeId);
    }

    [[nodiscard]] cysokl::Result<Variant> get(AnyView instance) const noexcept {
        if (getter == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::NotSupported, "Field has no getter");
        }
        if (!instance.isValid()) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Null or invalid instance view");
        }
        // Thunks static_cast the raw pointer to the owner type: reject any other type (type confusion).
        // Inheritance is handled by TypeRegistry::getField, which passes a view adjusted to the declaring type.
        if (ownerTypeId.isValid() && instance.typeId() != ownerTypeId) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Instance type does not own this field");
        }
        return getter(instance);
    }

    [[nodiscard]] cysokl::Status set(AnyMutView instance, const Variant& value) const noexcept {
        if (cysokl::hasAny(flags, FieldFlags::ReadOnly)) {
            return cysokl::Status(cysokl::ErrorCode::PermissionDenied, "Field is read-only");
        }
        if (setter == nullptr) {
            return cysokl::Status(cysokl::ErrorCode::NotSupported, "Field has no setter");
        }
        if (!instance.isValid()) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Null or invalid mutable instance view");
        }
        if (ownerTypeId.isValid() && instance.typeId() != ownerTypeId) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Instance type does not own this field");
        }
        return setter(instance, value);
    }
};

} // namespace cysigyr
