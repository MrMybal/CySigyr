// CySigyr - Variant.cpp
// Out-of-line helpers for Variant heap paths, conversions, views and equality.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/core/Variant.h"

#include <cmath>
#include <cstring>
#include <memory>
#include <new>

namespace cysigyr {

namespace detail {

HeapStringBox* allocHeapString(std::string_view text) noexcept {
    const usize totalBytes = sizeof(HeapStringBox) + text.size() + 1;
    void* mem = cysokl::alignedAlloc(totalBytes, alignof(std::max_align_t));
    if (mem == nullptr) {
        return nullptr;
    }
    auto* box = new (mem) HeapStringBox{text.size()};
    if (!text.empty()) {
        std::memcpy(box->chars(), text.data(), text.size());
    }
    box->chars()[text.size()] = '\0';
    return box;
}

void freeHeapString(HeapStringBox* box) noexcept {
    if (box != nullptr) {
        cysokl::alignedFree(box);
    }
}

ScriptCallableBlock* createScriptCallableBlock(const ScriptCallableOps* ops, void* target) noexcept {
    auto* block = new (std::nothrow) ScriptCallableBlock{};
    if (block != nullptr) {
        block->ops = ops;
        block->target = target;
    }
    return block;
}

void destroyScriptCallableBlock(ScriptCallableBlock* block) noexcept {
    if (block == nullptr) {
        return;
    }
    if (block->ops != nullptr && block->ops->destroy != nullptr) {
        block->ops->destroy(block->target);
    }
    delete block;
}

} // namespace detail

cysokl::Result<ScriptCallable> ScriptCallable::create(const ScriptCallableOps& ops, void* target) noexcept {
    if (ops.call == nullptr) {
        if (ops.destroy != nullptr) {
            ops.destroy(target);
        }
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "ScriptCallableOps::call is required");
    }
    detail::ScriptCallableBlock* block = detail::createScriptCallableBlock(&ops, target);
    if (block == nullptr) {
        if (ops.destroy != nullptr) {
            ops.destroy(target);
        }
        return cysokl::Status(cysokl::ErrorCode::OutOfMemory, "ScriptCallable allocation failed");
    }
    return ScriptCallable::adopt(block);
}

void Variant::copyHeapFrom(const Variant& other) noexcept {
    kind_ = VariantKind::Void;
    flags_ = 0;
    size_ = 0;
    aux_ = 0;

    if (other.kind_ == VariantKind::OwnedString) {
        const auto* src = other.loadHeapStringBox();
        if (src != nullptr) {
            detail::HeapStringBox* dst = detail::allocHeapString(std::string_view(src->chars(), src->length));
            if (dst != nullptr) {
                kind_ = VariantKind::OwnedString;
                flags_ = kFlagHeapAllocated;
                std::memcpy(storage_, &dst, sizeof(void*));
            }
        }
    } else if (other.kind_ == VariantKind::HeapObject) {
        const auto* src = other.loadHeapBoxHeader();
        if (src != nullptr && src->ops != nullptr) {
            void* cloned = src->ops->clone(src);
            if (cloned != nullptr) {
                kind_ = VariantKind::HeapObject;
                flags_ = kFlagHeapAllocated;
                std::memcpy(storage_, &cloned, sizeof(void*));
            }
        }
    } else if (other.kind_ == VariantKind::Callable) {
        initCallable(ScriptCallable(*other.callablePtr())); // retain: no allocation
    }
}

void Variant::destroyHeapSlow() noexcept {
    if (kind_ == VariantKind::OwnedString) {
        detail::freeHeapString(loadHeapStringBoxMut());
    } else if (kind_ == VariantKind::HeapObject) {
        auto* box = loadHeapBoxHeaderMut();
        if (box != nullptr && box->ops != nullptr) {
            box->ops->destroy(box);
        }
    } else if (kind_ == VariantKind::Callable) {
        std::destroy_at(std::launder(reinterpret_cast<ScriptCallable*>(storage_))); // release
    }
    flags_ = 0;
}

TypeId Variant::typeId() const noexcept {
    switch (kind_) {
    case VariantKind::Void: return TypeId::of<void>();
    case VariantKind::Bool: return TypeId::of<bool>();
    case VariantKind::I8: return TypeId::of<i8>();
    case VariantKind::I16: return TypeId::of<i16>();
    case VariantKind::I32: return TypeId::of<i32>();
    case VariantKind::I64: return TypeId::of<i64>();
    case VariantKind::U8: return TypeId::of<u8>();
    case VariantKind::U16: return TypeId::of<u16>();
    case VariantKind::U32: return TypeId::of<u32>();
    case VariantKind::U64: return TypeId::of<u64>();
    case VariantKind::F32: return TypeId::of<f32>();
    case VariantKind::F64: return TypeId::of<f64>();
    case VariantKind::Name: return TypeId::of<cysokl::Name>();
    case VariantKind::Uuid: return TypeId::of<cysokl::Uuid>();
    case VariantKind::EntityHandle: return TypeId::of<EntityHandle>();
    case VariantKind::Vec2f: return TypeId::of<Vec2f>();
    case VariantKind::Vec3f: return TypeId::of<Vec3f>();
    case VariantKind::Vec4f: return TypeId::of<Vec4f>();
    case VariantKind::Quatf: return TypeId::of<Quatf>();
    case VariantKind::DVec3: return TypeId::of<DVec3>();
    case VariantKind::StringView: return TypeId::of<std::string_view>();
    case VariantKind::OwnedString: return TypeId::of<std::string>();
    case VariantKind::Enum: return loadPod<EnumValue>().typeId;
    case VariantKind::TypedPtr: return loadPod<TypedPtrValue>().typeId;
    case VariantKind::ConstTypedPtr: return loadPod<ConstTypedPtrValue>().typeId;
    case VariantKind::InlinePod: return inlinePodTypeId();
    case VariantKind::HeapObject: {
        const auto* box = loadHeapBoxHeader();
        return box != nullptr ? box->typeId : TypeId{};
    }
    case VariantKind::Callable: return TypeId::of<ScriptCallable>();
    }
    return TypeId{};
}

namespace {

/// Exact or nothing: a fraction, a negative number, an infinity or a NaN is no unsigned value.
[[nodiscard]] std::optional<u64> wholeToU64(f64 v) noexcept {
    if (v >= 0.0 && v < 18446744073709551616.0 && std::trunc(v) == v) {
        return static_cast<u64>(v);
    }
    return std::nullopt;
}

} // namespace

std::optional<bool> Variant::asBool() const noexcept {
    switch (kind_) {
    case VariantKind::Bool: return loadPod<bool>();
    case VariantKind::I8: return loadPod<i8>() != 0;
    case VariantKind::I16: return loadPod<i16>() != 0;
    case VariantKind::I32: return loadPod<i32>() != 0;
    case VariantKind::I64: return loadPod<i64>() != 0;
    case VariantKind::U8: return loadPod<u8>() != 0;
    case VariantKind::U16: return loadPod<u16>() != 0;
    case VariantKind::U32: return loadPod<u32>() != 0;
    case VariantKind::U64: return loadPod<u64>() != 0;
    default: return std::nullopt;
    }
}

std::optional<i64> Variant::asI64() const noexcept {
    switch (kind_) {
    case VariantKind::Bool: return loadPod<bool>() ? 1 : 0;
    case VariantKind::I8: return static_cast<i64>(loadPod<i8>());
    case VariantKind::I16: return static_cast<i64>(loadPod<i16>());
    case VariantKind::I32: return static_cast<i64>(loadPod<i32>());
    case VariantKind::I64: return loadPod<i64>();
    case VariantKind::U8: return static_cast<i64>(loadPod<u8>());
    case VariantKind::U16: return static_cast<i64>(loadPod<u16>());
    case VariantKind::U32: return static_cast<i64>(loadPod<u32>());
    case VariantKind::U64: {
        const u64 v = loadPod<u64>();
        if (v <= static_cast<u64>(std::numeric_limits<i64>::max())) {
            return static_cast<i64>(v);
        }
        return std::nullopt;
    }
    case VariantKind::F32: {
        const f32 v = loadPod<f32>();
        if (std::isfinite(v) && v >= -9223372036854775808.0f && v < 9223372036854775808.0f) {
            return static_cast<i64>(v);
        }
        return std::nullopt;
    }
    case VariantKind::F64: {
        const f64 v = loadPod<f64>();
        if (std::isfinite(v) && v >= -9223372036854775808.0 && v < 9223372036854775808.0) {
            return static_cast<i64>(v);
        }
        return std::nullopt;
    }
    case VariantKind::Enum: return loadPod<EnumValue>().value;
    default: return std::nullopt;
    }
}

std::optional<u64> Variant::asU64() const noexcept {
    switch (kind_) {
    case VariantKind::Bool: return loadPod<bool>() ? 1ull : 0ull;
    case VariantKind::I8: {
        const i8 v = loadPod<i8>();
        return v >= 0 ? std::optional<u64>(static_cast<u64>(v)) : std::nullopt;
    }
    case VariantKind::I16: {
        const i16 v = loadPod<i16>();
        return v >= 0 ? std::optional<u64>(static_cast<u64>(v)) : std::nullopt;
    }
    case VariantKind::I32: {
        const i32 v = loadPod<i32>();
        return v >= 0 ? std::optional<u64>(static_cast<u64>(v)) : std::nullopt;
    }
    case VariantKind::I64: {
        const i64 v = loadPod<i64>();
        return v >= 0 ? std::optional<u64>(static_cast<u64>(v)) : std::nullopt;
    }
    case VariantKind::U8: return static_cast<u64>(loadPod<u8>());
    case VariantKind::U16: return static_cast<u64>(loadPod<u16>());
    case VariantKind::U32: return static_cast<u64>(loadPod<u32>());
    case VariantKind::U64: return loadPod<u64>();
    // Many script languages only have floating-point numbers.
    case VariantKind::F32: return wholeToU64(static_cast<f64>(loadPod<f32>()));
    case VariantKind::F64: return wholeToU64(loadPod<f64>());
    case VariantKind::Enum: {
        const i64 v = loadPod<EnumValue>().value;
        return v >= 0 ? std::optional<u64>(static_cast<u64>(v)) : std::nullopt;
    }
    case VariantKind::EntityHandle: return loadPod<EntityHandle>().raw();
    default: return std::nullopt;
    }
}

std::optional<f64> Variant::asF64() const noexcept {
    switch (kind_) {
    case VariantKind::I8: return static_cast<f64>(loadPod<i8>());
    case VariantKind::I16: return static_cast<f64>(loadPod<i16>());
    case VariantKind::I32: return static_cast<f64>(loadPod<i32>());
    case VariantKind::I64: return static_cast<f64>(loadPod<i64>());
    case VariantKind::U8: return static_cast<f64>(loadPod<u8>());
    case VariantKind::U16: return static_cast<f64>(loadPod<u16>());
    case VariantKind::U32: return static_cast<f64>(loadPod<u32>());
    case VariantKind::U64: return static_cast<f64>(loadPod<u64>());
    case VariantKind::F32: return static_cast<f64>(loadPod<f32>());
    case VariantKind::F64: return loadPod<f64>();
    default: return std::nullopt;
    }
}

std::optional<std::string_view> Variant::asStringView() const noexcept {
    if (kind_ == VariantKind::StringView) {
        return loadPod<std::string_view>();
    }
    if (kind_ == VariantKind::OwnedString) {
        if (!isHeapAllocated()) {
            return std::string_view(reinterpret_cast<const char*>(storage_), size_);
        }
        const auto* box = loadHeapStringBox();
        return box != nullptr ? std::optional<std::string_view>(std::string_view(box->chars(), box->length))
                              : std::nullopt;
    }
    if (kind_ == VariantKind::Name) {
        return loadPod<cysokl::Name>().view();
    }
    return std::nullopt;
}

AnyView Variant::asAnyView() const noexcept {
    switch (kind_) {
    case VariantKind::Void:
    // OwnedString storage holds raw chars (inline) or a HeapStringBox*, never a std::string object:
    // exposing it as TypeId<std::string> would make tryAs<std::string>() undefined behavior.
    case VariantKind::OwnedString: return AnyView{};
    case VariantKind::TypedPtr: {
        const auto p = loadPod<TypedPtrValue>();
        return AnyView::fromRaw(p.ptr, p.typeId);
    }
    case VariantKind::ConstTypedPtr: {
        const auto p = loadPod<ConstTypedPtrValue>();
        return AnyView::fromRaw(p.ptr, p.typeId);
    }
    case VariantKind::HeapObject: {
        const auto* box = loadHeapBoxHeader();
        if (box == nullptr || box->ops == nullptr) {
            return AnyView{};
        }
        return AnyView::fromRaw(box->ops->payload(box), box->typeId);
    }
    // The storage holds a real ScriptCallable object: a view of it is a valid cysigyr.Callable view.
    case VariantKind::Callable: return AnyView::fromRaw(callablePtr(), TypeId::of<ScriptCallable>());
    default: return AnyView::fromRaw(storage_, typeId());
    }
}

AnyMutView Variant::asAnyMutView() noexcept {
    switch (kind_) {
    case VariantKind::Void:
    case VariantKind::OwnedString:
    case VariantKind::ConstTypedPtr:
    // Writing a ScriptCallable through a raw view would bypass the reference count.
    case VariantKind::Callable: return AnyMutView{};
    case VariantKind::TypedPtr: {
        const auto p = loadPod<TypedPtrValue>();
        return AnyMutView::fromRaw(p.ptr, p.typeId);
    }
    case VariantKind::HeapObject: {
        auto* box = loadHeapBoxHeaderMut();
        if (box == nullptr || box->ops == nullptr) {
            return AnyMutView{};
        }
        return AnyMutView::fromRaw(box->ops->payloadMut(box), box->typeId);
    }
    default: return AnyMutView::fromRaw(storage_, typeId());
    }
}

bool operator==(const Variant& a, const Variant& b) noexcept {
    if (a.kind_ != b.kind_) {
        if ((a.kind_ == VariantKind::StringView || a.kind_ == VariantKind::OwnedString) &&
            (b.kind_ == VariantKind::StringView || b.kind_ == VariantKind::OwnedString)) {
            return a.asStringView() == b.asStringView();
        }
        return false;
    }
    switch (a.kind_) {
    case VariantKind::Void: return true;
    case VariantKind::Bool: return a.loadPod<bool>() == b.loadPod<bool>();
    case VariantKind::I8: return a.loadPod<i8>() == b.loadPod<i8>();
    case VariantKind::I16: return a.loadPod<i16>() == b.loadPod<i16>();
    case VariantKind::I32: return a.loadPod<i32>() == b.loadPod<i32>();
    case VariantKind::I64: return a.loadPod<i64>() == b.loadPod<i64>();
    case VariantKind::U8: return a.loadPod<u8>() == b.loadPod<u8>();
    case VariantKind::U16: return a.loadPod<u16>() == b.loadPod<u16>();
    case VariantKind::U32: return a.loadPod<u32>() == b.loadPod<u32>();
    case VariantKind::U64: return a.loadPod<u64>() == b.loadPod<u64>();
    case VariantKind::F32: return a.loadPod<f32>() == b.loadPod<f32>();
    case VariantKind::F64: return a.loadPod<f64>() == b.loadPod<f64>();
    case VariantKind::Name: return a.loadPod<cysokl::Name>() == b.loadPod<cysokl::Name>();
    case VariantKind::Uuid: return a.loadPod<cysokl::Uuid>() == b.loadPod<cysokl::Uuid>();
    case VariantKind::EntityHandle: return a.loadPod<EntityHandle>() == b.loadPod<EntityHandle>();
    case VariantKind::Vec2f: return a.loadPod<Vec2f>() == b.loadPod<Vec2f>();
    case VariantKind::Vec3f: return a.loadPod<Vec3f>() == b.loadPod<Vec3f>();
    case VariantKind::Vec4f: return a.loadPod<Vec4f>() == b.loadPod<Vec4f>();
    case VariantKind::Quatf: return a.loadPod<Quatf>() == b.loadPod<Quatf>();
    case VariantKind::DVec3: return a.loadPod<DVec3>() == b.loadPod<DVec3>();
    case VariantKind::StringView:
    case VariantKind::OwnedString: return a.asStringView() == b.asStringView();
    case VariantKind::Enum: return a.loadPod<EnumValue>() == b.loadPod<EnumValue>();
    case VariantKind::TypedPtr: return a.loadPod<TypedPtrValue>() == b.loadPod<TypedPtrValue>();
    case VariantKind::ConstTypedPtr: return a.loadPod<ConstTypedPtrValue>() == b.loadPod<ConstTypedPtrValue>();
    case VariantKind::InlinePod:
        return a.size_ == b.size_ && a.inlinePodTypeId() == b.inlinePodTypeId() &&
               std::memcmp(a.storage_, b.storage_, a.size_) == 0;
    case VariantKind::HeapObject: {
        const auto* ab = a.loadHeapBoxHeader();
        const auto* bb = b.loadHeapBoxHeader();
        if (ab == bb) {
            return true;
        }
        // Same TypeId => same C++ type: `ops` may legitimately differ when the two boxes were created by
        // different DLLs (one heapOpsFor<T> instance per module), so it is not compared.
        if (ab == nullptr || bb == nullptr || ab->typeId != bb->typeId || ab->ops == nullptr) {
            return false;
        }
        return ab->ops->equals(ab, bb);
    }
    case VariantKind::Callable: return *a.callablePtr() == *b.callablePtr();
    }
    return false;
}

} // namespace cysigyr
