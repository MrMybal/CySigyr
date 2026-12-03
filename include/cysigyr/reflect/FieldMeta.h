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

struct FieldMeta {
    static constexpr usize kInvalidOffset = ~usize{0};

    using GetterFn = cysokl::Result<Variant> (*)(AnyView instance) noexcept;
    using SetterFn = cysokl::Status (*)(AnyMutView instance, const Variant& value) noexcept;

    std::string name;
    u64 nameHash = 0; ///< XXH64 of `name` (filled by TypeRegistry::registerType) for integer-compare lookups.
    FieldId id{};
    TypeId typeId{};
    TypeId ownerTypeId{};
    usize offset = kInvalidOffset;
    usize size = 0;
    usize alignment = 0;
    FieldFlags flags = FieldFlags::None;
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
