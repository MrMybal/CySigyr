// CySigyr - ContainerOps.h
// Type-erased operations on reflected containers and values, shared by FieldMeta and TypeMeta:
//   - SequenceOps: cysokl::Vector<T> (element-by-element, zero-copy views);
//   - MapOps: cysokl::HashMap<K, V> (keyed access, allocation-free visitation);
//   - BoxingOps: copy or move an instance into a Variant.
// One constant instance per C++ type (static storage, never freed). They point at functions of the module that
// instantiated them: like HeapObject Variants, they must not be used after that module (DLL / .so) is unloaded,
// which TypeRegistry guarantees for the TypeMeta / FieldMeta that hold them.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/AnyView.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysokl/types/Delegate.h"
#include "cysokl/types/Status.h"

namespace cysigyr {

/// Element access for a sequence (cysokl::Vector<T>), so that a host can read and write it element by element
/// (as text, for instance): each element is a typed, zero-copy view.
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

/// Keyed access for a map (cysokl::HashMap<K, V>). Keys are passed as Variants and converted with
/// Variant::extract<K>() (string keys are looked up from a string view without building a K). Values are typed,
/// zero-copy views. Views are invalidated by any insertion or erase (cysokl::HashMap rules).
struct MapOps {
    /// Visitor of forEach: return false to stop.
    using ConstVisitor = cysokl::FunctionRef<bool(const void* key, const void* value)>;
    using Visitor = cysokl::FunctionRef<bool(const void* key, void* value)>;

    TypeId keyTypeId{};
    TypeId valueTypeId{};
    usize (*size)(const void* map) noexcept = nullptr;
    /// Value of `key`, nullptr when absent or when `key` does not convert to the key type.
    const void* (*find)(const void* map, const Variant& key) noexcept = nullptr;
    void* (*findMut)(void* map, const Variant& key) noexcept = nullptr;
    /// InvalidArgument when the key or the value does not convert. nullptr when the value is not copy-assignable.
    cysokl::Status (*insertOrAssign)(void* map, const Variant& key, const Variant& value) noexcept = nullptr;
    /// True when an entry was removed.
    bool (*erase)(void* map, const Variant& key) noexcept = nullptr;
    void (*clear)(void* map) noexcept = nullptr;
    /// Visits every entry (unspecified order) without allocating.
    void (*forEach)(const void* map, ConstVisitor visitor) noexcept = nullptr;
    void (*forEachMut)(void* map, Visitor visitor) noexcept = nullptr;

    [[nodiscard]] usize count(AnyView map) const noexcept { return map.isValid() ? size(map.rawPtr()) : 0; }

    [[nodiscard]] AnyView at(AnyView map, const Variant& key) const noexcept {
        const void* p = map.isValid() ? find(map.rawPtr(), key) : nullptr;
        return p != nullptr ? AnyView::fromRaw(p, valueTypeId) : AnyView{};
    }
    [[nodiscard]] AnyMutView at(AnyMutView map, const Variant& key) const noexcept {
        void* p = map.isValid() ? findMut(map.rawPtr(), key) : nullptr;
        return p != nullptr ? AnyMutView::fromRaw(p, valueTypeId) : AnyMutView{};
    }
};

/// Copies or moves an instance into a Variant (HeapObject box, or InlinePod for small trivially copyable types),
/// tagged with the TypeId given by the caller (TypeMeta::boxCopy / boxMove pass TypeMeta::id).
struct BoxingOps {
    Variant (*copy)(const void* instance, TypeId id) noexcept = nullptr;
    /// nullptr when the type is not move-constructible. Leaves `instance` moved-from.
    Variant (*move)(void* instance, TypeId id) noexcept = nullptr;
};

} // namespace cysigyr
