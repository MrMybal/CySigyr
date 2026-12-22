// CySigyr - cysigyr_c.cpp
// Stable pure-C ABI implementation backed by CySigyr::Core.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/c_api/cysigyr_c.h"

#include "CAbiInternal.h"

#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysigyr/core/Version.h"
#include "cysigyr/reflect/TypeRegistry.h"
#include "cysigyr/schema/SchemaExporter.h"

#include <array>
#include <cstring>
#include <new>

namespace cysigyr::cabi {

[[nodiscard]] const TypeRegistry* asReg(const cysigyr_registry_t* r) noexcept {
    return reinterpret_cast<const TypeRegistry*>(r);
}

[[nodiscard]] TypeRegistry* asRegMut(cysigyr_registry_t* r) noexcept { return reinterpret_cast<TypeRegistry*>(r); }

[[nodiscard]] const TypeMeta* asType(const cysigyr_type_t* t) noexcept { return reinterpret_cast<const TypeMeta*>(t); }

[[nodiscard]] const EnumMeta* asEnum(const cysigyr_enum_t* e) noexcept { return reinterpret_cast<const EnumMeta*>(e); }

cysigyr_status_t mapStatus(cysokl::Status s) noexcept {
    if (s.ok()) {
        return CYSIGYR_OK;
    }
    switch (s.code()) {
    case cysokl::ErrorCode::InvalidArgument: return CYSIGYR_ERR_INVALID_ARG;
    case cysokl::ErrorCode::NotFound: return CYSIGYR_ERR_NOT_FOUND;
    case cysokl::ErrorCode::AlreadyExists: return CYSIGYR_ERR_ALREADY_EXISTS;
    case cysokl::ErrorCode::PermissionDenied: return CYSIGYR_ERR_PERMISSION_DENIED;
    case cysokl::ErrorCode::OutOfRange: return CYSIGYR_ERR_OUT_OF_RANGE;
    case cysokl::ErrorCode::NotSupported: return CYSIGYR_ERR_NOT_SUPPORTED;
    case cysokl::ErrorCode::InvalidState: return CYSIGYR_ERR_INVALID_STATE;
    default: return CYSIGYR_ERR_INTERNAL;
    }
}

cysokl::Status toStatus(cysigyr_status_t s) noexcept {
    switch (s) {
    case CYSIGYR_OK: return cysokl::Status::success();
    case CYSIGYR_ERR_INVALID_ARG: return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "C callable: invalid argument");
    case CYSIGYR_ERR_NOT_FOUND: return cysokl::Status(cysokl::ErrorCode::NotFound, "C callable: not found");
    case CYSIGYR_ERR_ALREADY_EXISTS: return cysokl::Status(cysokl::ErrorCode::AlreadyExists, "C callable: already exists");
    case CYSIGYR_ERR_PERMISSION_DENIED:
        return cysokl::Status(cysokl::ErrorCode::PermissionDenied, "C callable: permission denied");
    case CYSIGYR_ERR_OUT_OF_RANGE: return cysokl::Status(cysokl::ErrorCode::OutOfRange, "C callable: out of range");
    case CYSIGYR_ERR_NOT_SUPPORTED: return cysokl::Status(cysokl::ErrorCode::NotSupported, "C callable: not supported");
    case CYSIGYR_ERR_INVALID_STATE: return cysokl::Status(cysokl::ErrorCode::InvalidState, "C callable: invalid state");
    case CYSIGYR_ERR_BUFFER_TOO_SMALL:
    case CYSIGYR_ERR_INTERNAL: break;
    }
    return cysokl::Status(cysokl::ErrorCode::Internal, "C callable failed");
}

Variant fromCVariant(const cysigyr_variant_t& cv, CValue mode) noexcept {
    switch (static_cast<cysigyr_variant_kind_t>(cv.kind)) {
    case CYSIGYR_VARIANT_VOID: return Variant::makeVoid();
    case CYSIGYR_VARIANT_BOOL: return Variant(cv.value.b);
    case CYSIGYR_VARIANT_I64: return Variant(static_cast<i64>(cv.value.i64));
    case CYSIGYR_VARIANT_U64: return Variant(static_cast<u64>(cv.value.u64));
    case CYSIGYR_VARIANT_F32: return Variant(cv.value.f32);
    case CYSIGYR_VARIANT_F64: return Variant(cv.value.f64);
    case CYSIGYR_VARIANT_STRING: {
        const std::string_view text(cv.value.str.data != nullptr ? cv.value.str.data : "", cv.value.str.length);
        return mode == CValue::Owned ? Variant::fromOwnedString(text) : Variant(text);
    }
    case CYSIGYR_VARIANT_CALLABLE: {
        auto* block = reinterpret_cast<detail::ScriptCallableBlock*>(cv.value.callable);
        return Variant(mode == CValue::Owned ? ScriptCallable::adopt(block) : ScriptCallable::borrow(block));
    }
    case CYSIGYR_VARIANT_VEC3F: return Variant(Vec3f{cv.value.vec3f.x, cv.value.vec3f.y, cv.value.vec3f.z});
    case CYSIGYR_VARIANT_DVEC3: return Variant(DVec3{cv.value.dvec3.x, cv.value.dvec3.y, cv.value.dvec3.z});
    case CYSIGYR_VARIANT_ENUM: return Variant::fromEnum(TypeId::fromValue(cv.type_id), static_cast<i64>(cv.value.i64));
    case CYSIGYR_VARIANT_PTR: return Variant::fromPtr(cv.value.ptr, TypeId::fromValue(cv.type_id));
    case CYSIGYR_VARIANT_CONST_PTR: return Variant::fromConstPtr(cv.value.const_ptr, TypeId::fromValue(cv.type_id));
    case CYSIGYR_VARIANT_ENTITY_HANDLE: return Variant(EntityHandle(cv.value.u64));
    case CYSIGYR_VARIANT_VEC2F: return Variant(Vec2f{cv.value.vec2f.x, cv.value.vec2f.y});
    case CYSIGYR_VARIANT_VEC4F:
        return Variant(Vec4f{cv.value.vec4f.x, cv.value.vec4f.y, cv.value.vec4f.z, cv.value.vec4f.w});
    case CYSIGYR_VARIANT_QUATF:
        return Variant(Quatf{cv.value.vec4f.x, cv.value.vec4f.y, cv.value.vec4f.z, cv.value.vec4f.w});
    case CYSIGYR_VARIANT_UUID: {
        cysokl::Uuid uuid{};
        std::memcpy(uuid.bytes.data(), cv.value.uuid, sizeof(cv.value.uuid));
        return Variant(uuid);
    }
    }
    return Variant::makeVoid();
}

cysigyr_status_t toCVariant(const Variant& v, cysigyr_variant_t& out, std::string* scratch, CValue mode) {
    std::memset(&out, 0, sizeof(out));
    out.type_id = v.typeId().value();
    switch (v.kind()) {
    case VariantKind::Void: out.kind = CYSIGYR_VARIANT_VOID; break;
    case VariantKind::Bool:
        out.kind = CYSIGYR_VARIANT_BOOL;
        out.value.b = v.tryGet<bool>().value_or(false);
        break;
    case VariantKind::I8:
    case VariantKind::I16:
    case VariantKind::I32:
    case VariantKind::I64:
        out.kind = CYSIGYR_VARIANT_I64;
        out.value.i64 = v.asI64().value_or(0);
        break;
    case VariantKind::U8:
    case VariantKind::U16:
    case VariantKind::U32:
    case VariantKind::U64:
        out.kind = CYSIGYR_VARIANT_U64;
        out.value.u64 = v.asU64().value_or(0);
        break;
    case VariantKind::F32:
        out.kind = CYSIGYR_VARIANT_F32;
        out.value.f32 = v.tryGet<f32>().value_or(0.0f);
        break;
    case VariantKind::F64:
        out.kind = CYSIGYR_VARIANT_F64;
        out.value.f64 = v.tryGet<f64>().value_or(0.0);
        break;
    case VariantKind::Name:
    case VariantKind::StringView: {
        out.kind = CYSIGYR_VARIANT_STRING;
        const auto sv = v.asStringView().value_or(std::string_view{});
        out.value.str.data = sv.data();
        out.value.str.length = sv.size();
        break;
    }
    case VariantKind::OwnedString: {
        out.kind = CYSIGYR_VARIANT_STRING;
        const auto sv = v.asStringView().value_or(std::string_view{});
        if (scratch != nullptr) {
            scratch->assign(sv.data(), sv.size());
            out.value.str.data = scratch->c_str();
            out.value.str.length = scratch->size();
        } else {
            out.value.str.data = sv.data();
            out.value.str.length = sv.size();
        }
        break;
    }
    case VariantKind::Vec2f: {
        out.kind = CYSIGYR_VARIANT_VEC2F;
        const auto vec = v.tryGet<Vec2f>().value_or(Vec2f{});
        out.value.vec2f = cysigyr_vec2f_t{vec.x, vec.y};
        break;
    }
    case VariantKind::Vec4f: {
        out.kind = CYSIGYR_VARIANT_VEC4F;
        const auto vec = v.tryGet<Vec4f>().value_or(Vec4f{});
        out.value.vec4f = cysigyr_vec4f_t{vec.x, vec.y, vec.z, vec.w};
        break;
    }
    case VariantKind::Quatf: {
        out.kind = CYSIGYR_VARIANT_QUATF;
        const auto q = v.tryGet<Quatf>().value_or(Quatf{});
        out.value.vec4f = cysigyr_vec4f_t{q.x, q.y, q.z, q.w};
        break;
    }
    case VariantKind::Uuid: {
        out.kind = CYSIGYR_VARIANT_UUID;
        const auto uuid = v.tryGet<cysokl::Uuid>().value_or(cysokl::Uuid{});
        std::memcpy(out.value.uuid, uuid.bytes.data(), sizeof(out.value.uuid));
        break;
    }
    case VariantKind::Vec3f: {
        out.kind = CYSIGYR_VARIANT_VEC3F;
        const auto vec = v.tryGet<Vec3f>().value_or(Vec3f{});
        out.value.vec3f = cysigyr_vec3f_t{vec.x, vec.y, vec.z};
        break;
    }
    case VariantKind::DVec3: {
        out.kind = CYSIGYR_VARIANT_DVEC3;
        const auto vec = v.tryGet<DVec3>().value_or(DVec3{});
        out.value.dvec3 = cysigyr_dvec3_t{vec.x, vec.y, vec.z};
        break;
    }
    case VariantKind::Enum: {
        out.kind = CYSIGYR_VARIANT_ENUM;
        const auto e = v.tryGet<EnumValue>().value_or(EnumValue{});
        out.type_id = e.typeId.value();
        out.value.i64 = e.value;
        break;
    }
    case VariantKind::TypedPtr: {
        out.kind = CYSIGYR_VARIANT_PTR;
        const auto p = v.tryGet<TypedPtrValue>().value_or(TypedPtrValue{});
        out.type_id = p.typeId.value();
        out.value.ptr = p.ptr;
        break;
    }
    case VariantKind::ConstTypedPtr: {
        out.kind = CYSIGYR_VARIANT_CONST_PTR;
        const auto p = v.tryGet<ConstTypedPtrValue>().value_or(ConstTypedPtrValue{});
        out.type_id = p.typeId.value();
        out.value.const_ptr = p.ptr;
        break;
    }
    case VariantKind::EntityHandle:
        out.kind = CYSIGYR_VARIANT_ENTITY_HANDLE;
        out.value.u64 = v.tryGet<EntityHandle>().value_or(EntityHandle{}).raw();
        break;
    case VariantKind::Callable: {
        out.kind = CYSIGYR_VARIANT_CALLABLE;
        ScriptCallable callable = v.tryGet<ScriptCallable>().value_or(ScriptCallable{});
        // Borrowed: `v` keeps its own reference alive for as long as `out` is used.
        out.value.callable = reinterpret_cast<cysigyr_callable_t*>(mode == CValue::Owned ? callable.detach()
                                                                                         : callable.rawBlock());
        break;
    }
    case VariantKind::InlinePod:
    case VariantKind::HeapObject:
        // C has no kind for these. Borrowed: `v` holds the object for as long as `out` is used, so point at it.
        if (mode == CValue::Owned) {
            out.kind = CYSIGYR_VARIANT_VOID;
            return CYSIGYR_ERR_NOT_SUPPORTED;
        }
        out.kind = CYSIGYR_VARIANT_CONST_PTR;
        out.value.const_ptr = v.asAnyView().rawPtr();
        break;
    }
    return CYSIGYR_OK;
}

/// Released by cysigyr_release_thread_buffers().
std::string* resultScratch() noexcept {
    thread_local std::string tlScratch;
    return &tlScratch;
}

} // namespace cysigyr::cabi

namespace {

using namespace cysigyr;
using namespace cysigyr::cabi;

/// A callable implemented in C: the vtable and target given to cysigyr_callable_create.
struct CCallableTarget {
    const cysigyr_callable_vtable_t* vtable = nullptr;
    void* target = nullptr;

    static cysokl::Result<Variant> call(void* self, cysokl::Span<const Variant> args) noexcept {
        const auto* bridge = static_cast<const CCallableTarget*>(self);
        if (args.size() > kMaxCallArgs) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Too many arguments for a C callable");
        }
        try {
            std::array<cysigyr_variant_t, kMaxCallArgs> cArgs{};
            for (usize i = 0; i < args.size(); ++i) {
                (void)toCVariant(args[i], cArgs[i], nullptr, CValue::Borrowed); // `args` outlive the call
            }
            cysigyr_variant_t out{};
            out.kind = CYSIGYR_VARIANT_VOID;
            const cysigyr_status_t st = bridge->vtable->call(bridge->target, cArgs.data(), args.size(), &out);
            Variant result = fromCVariant(out, CValue::Owned); // copies the string, adopts the callable
            if (st != CYSIGYR_OK) {
                return toStatus(st);
            }
            return result;
        } catch (...) {
            return cysokl::Status(cysokl::ErrorCode::Internal, "C callable bridge failed");
        }
    }

    static void destroy(void* self) noexcept {
        auto* bridge = static_cast<CCallableTarget*>(self);
        if (bridge->vtable->destroy != nullptr) {
            bridge->vtable->destroy(bridge->target);
        }
        delete bridge;
    }

    static constexpr ScriptCallableOps kOps{&call, &destroy, nullptr};
};

/// Per-thread JSON of the last schema size query (two-step protocol of cysigyr_export_schema_json).
struct SchemaCache {
    const TypeRegistry* registry = nullptr;
    u64 generation = 0;
    std::string json;
};

[[nodiscard]] SchemaCache& schemaCache() noexcept {
    thread_local SchemaCache tlCache;
    return tlCache;
}

#if CYSIGYR_WITH_SCRIPT_BINDINGS
struct CSignalBridge {
    cysigyr_signal_callback_t callback = nullptr;
    void* userData = nullptr;
};
#endif

} // namespace

extern "C" {

const char* cysigyr_version_string(void) noexcept { return cysigyr::versionString(); }

void cysigyr_release_thread_buffers(void) noexcept {
    std::string().swap(*resultScratch());
    schemaCache() = SchemaCache{};
}

cysigyr_type_id_t cysigyr_type_id_from_name(const char* canonical_name) noexcept {
    if (canonical_name == nullptr) {
        return 0;
    }
    return cysigyr::TypeId::fromName(canonical_name).value();
}

cysigyr_module_id_t cysigyr_module_id_from_name(const char* module_name) noexcept {
    if (module_name == nullptr) {
        return 0;
    }
    return cysigyr::ModuleId::fromName(module_name).value();
}

cysigyr_registry_t* cysigyr_registry_create(void) noexcept {
    return reinterpret_cast<cysigyr_registry_t*>(new (std::nothrow) TypeRegistry());
}

void cysigyr_registry_destroy(cysigyr_registry_t* reg) noexcept { delete asRegMut(reg); }

void cysigyr_install_global_registry(cysigyr_registry_t* reg) noexcept { TypeRegistry::installGlobal(asRegMut(reg)); }

size_t cysigyr_registry_register_static_declarations(cysigyr_registry_t* reg) noexcept {
    try {
        return reg != nullptr ? asRegMut(reg)->registerStaticDeclarations() : 0;
    } catch (...) {
        return 0;
    }
}

cysigyr_registry_t* cysigyr_global_registry(void) noexcept {
    return reinterpret_cast<cysigyr_registry_t*>(TypeRegistry::installedGlobal());
}

size_t cysigyr_registry_type_count(const cysigyr_registry_t* reg) noexcept {
    return reg != nullptr ? asReg(reg)->typeCount() : 0;
}

size_t cysigyr_registry_enum_count(const cysigyr_registry_t* reg) noexcept {
    return reg != nullptr ? asReg(reg)->enumCount() : 0;
}

const cysigyr_type_t* cysigyr_registry_find_type(const cysigyr_registry_t* reg, cysigyr_type_id_t type_id) noexcept {
    if (reg == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<const cysigyr_type_t*>(asReg(reg)->findType(TypeId::fromValue(type_id)));
}

const cysigyr_type_t* cysigyr_registry_find_type_by_name(const cysigyr_registry_t* reg, const char* canonical_name) noexcept {
    if (reg == nullptr || canonical_name == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<const cysigyr_type_t*>(asReg(reg)->findType(std::string_view(canonical_name)));
}

const cysigyr_enum_t* cysigyr_registry_find_enum(const cysigyr_registry_t* reg, cysigyr_type_id_t enum_id) noexcept {
    if (reg == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<const cysigyr_enum_t*>(asReg(reg)->findEnum(TypeId::fromValue(enum_id)));
}

const cysigyr_enum_t* cysigyr_registry_find_enum_by_name(const cysigyr_registry_t* reg, const char* canonical_name) noexcept {
    if (reg == nullptr || canonical_name == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<const cysigyr_enum_t*>(asReg(reg)->findEnum(std::string_view(canonical_name)));
}

bool cysigyr_registry_is_derived_from(const cysigyr_registry_t* reg, cysigyr_type_id_t derived_id,
                                      cysigyr_type_id_t base_id) noexcept {
    if (reg == nullptr) {
        return false;
    }
    return asReg(reg)->isDerivedFrom(TypeId::fromValue(derived_id), TypeId::fromValue(base_id));
}

size_t cysigyr_registry_unregister_module(cysigyr_registry_t* reg, cysigyr_module_id_t module_id) noexcept {
    try {
        if (reg == nullptr) {
            return 0;
        }
        return asRegMut(reg)->unregisterModule(ModuleId::fromValue(module_id));
    } catch (...) {
        return 0;
    }
}

cysigyr_type_id_t cysigyr_type_id(const cysigyr_type_t* type) noexcept {
    return type != nullptr ? asType(type)->id.value() : 0;
}

const char* cysigyr_type_name(const cysigyr_type_t* type) noexcept {
    return type != nullptr ? asType(type)->canonicalName.c_str() : "";
}

size_t cysigyr_type_size(const cysigyr_type_t* type) noexcept { return type != nullptr ? asType(type)->size : 0; }

size_t cysigyr_type_alignment(const cysigyr_type_t* type) noexcept { return type != nullptr ? asType(type)->alignment : 0; }

size_t cysigyr_type_field_count(const cysigyr_type_t* type) noexcept {
    return type != nullptr ? asType(type)->fields.size() : 0;
}

const char* cysigyr_type_field_name(const cysigyr_type_t* type, size_t index) noexcept {
    if (type == nullptr || index >= asType(type)->fields.size()) {
        return nullptr;
    }
    return asType(type)->fields[index].name.c_str();
}

cysigyr_field_id_t cysigyr_type_field_id(const cysigyr_type_t* type, size_t index) noexcept {
    if (type == nullptr || index >= asType(type)->fields.size()) {
        return 0;
    }
    return asType(type)->fields[index].id.value();
}

size_t cysigyr_type_method_count(const cysigyr_type_t* type) noexcept {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    return type != nullptr ? asType(type)->methods.size() : 0;
#else
    (void)type;
    return 0;
#endif
}

const char* cysigyr_type_method_name(const cysigyr_type_t* type, size_t index) noexcept {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    if (type == nullptr || index >= asType(type)->methods.size()) {
        return nullptr;
    }
    return asType(type)->methods[index].name.c_str();
#else
    (void)type;
    (void)index;
    return nullptr;
#endif
}

size_t cysigyr_type_signal_count(const cysigyr_type_t* type) noexcept {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    return type != nullptr ? asType(type)->signals.size() : 0;
#else
    (void)type;
    return 0;
#endif
}

const char* cysigyr_type_signal_name(const cysigyr_type_t* type, size_t index) noexcept {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    if (type == nullptr || index >= asType(type)->signals.size()) {
        return nullptr;
    }
    return asType(type)->signals[index].name.c_str();
#else
    (void)type;
    (void)index;
    return nullptr;
#endif
}

void* cysigyr_type_create_instance(const cysigyr_type_t* type) noexcept {
    if (type == nullptr) {
        return nullptr;
    }
    return asType(type)->createInstance().rawPtr();
}

void cysigyr_type_destroy_instance(const cysigyr_type_t* type, void* instance) noexcept {
    if (type == nullptr || instance == nullptr) {
        return;
    }
    const TypeMeta* tm = asType(type);
    tm->destroyInstance(AnyMutView::fromRaw(instance, tm->id));
}

const char* cysigyr_enum_to_string(const cysigyr_enum_t* e, int64_t value) noexcept {
    if (e == nullptr) {
        return nullptr;
    }
    const EnumEntry* entry = asEnum(e)->findByValue(value);
    return entry != nullptr ? entry->name.c_str() : nullptr;
}

cysigyr_status_t cysigyr_enum_from_string(const cysigyr_enum_t* e, const char* name, int64_t* out_value) noexcept {
    if (e == nullptr || name == nullptr || out_value == nullptr) {
        return CYSIGYR_ERR_INVALID_ARG;
    }
    const auto parsed = asEnum(e)->fromString(name);
    if (!parsed) {
        return CYSIGYR_ERR_NOT_FOUND;
    }
    *out_value = *parsed;
    return CYSIGYR_OK;
}

cysigyr_status_t cysigyr_get_field(const cysigyr_registry_t* reg, cysigyr_type_id_t type_id, const void* instance,
                                   const char* field_name, cysigyr_variant_t* out_value) noexcept {
    try {
        if (reg == nullptr || instance == nullptr || field_name == nullptr || out_value == nullptr) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        auto res = asReg(reg)->getField(AnyView::fromRaw(instance, TypeId::fromValue(type_id)), field_name);
        if (res.failed()) {
            return mapStatus(res.status());
        }
        return toCVariant(res.value(), *out_value, resultScratch(), CValue::Owned);
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_status_t cysigyr_set_field(const cysigyr_registry_t* reg, cysigyr_type_id_t type_id, void* instance,
                                   const char* field_name, const cysigyr_variant_t* value) noexcept {
    try {
        if (reg == nullptr || instance == nullptr || field_name == nullptr || value == nullptr) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        const Variant cppVal = fromCVariant(*value);
        return mapStatus(
            asReg(reg)->setField(AnyMutView::fromRaw(instance, TypeId::fromValue(type_id)), field_name, cppVal));
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_status_t cysigyr_invoke_method(const cysigyr_registry_t* reg, cysigyr_type_id_t type_id, void* instance,
                                       const char* method_name, const cysigyr_variant_t* args, size_t arg_count,
                                       cysigyr_variant_t* out_result) noexcept {
    try {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        if (reg == nullptr || instance == nullptr || method_name == nullptr || arg_count > MethodMeta::kMaxParams ||
            (arg_count > 0 && args == nullptr)) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        std::array<Variant, MethodMeta::kMaxParams> cppArgs{};
        for (size_t i = 0; i < arg_count; ++i) {
            cppArgs[i] = fromCVariant(args[i]);
        }
        auto res = asReg(reg)->invoke(AnyMutView::fromRaw(instance, TypeId::fromValue(type_id)), method_name,
                                      cysokl::Span<const Variant>(cppArgs.data(), arg_count));
        if (res.failed()) {
            return mapStatus(res.status());
        }
        if (out_result != nullptr) {
            return toCVariant(res.value(), *out_result, resultScratch(), CValue::Owned);
        }
        return CYSIGYR_OK;
#else
        (void)reg;
        (void)type_id;
        (void)instance;
        (void)method_name;
        (void)args;
        (void)arg_count;
        (void)out_result;
        return CYSIGYR_ERR_NOT_SUPPORTED;
#endif
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_status_t cysigyr_invoke_static(const cysigyr_registry_t* reg, cysigyr_type_id_t type_id,
                                       const char* method_name, const cysigyr_variant_t* args, size_t arg_count,
                                       cysigyr_variant_t* out_result) noexcept {
    try {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        if (reg == nullptr || method_name == nullptr || arg_count > MethodMeta::kMaxParams ||
            (arg_count > 0 && args == nullptr)) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        std::array<Variant, MethodMeta::kMaxParams> cppArgs{};
        for (size_t i = 0; i < arg_count; ++i) {
            cppArgs[i] = fromCVariant(args[i]);
        }
        auto res = asReg(reg)->invokeStatic(TypeId::fromValue(type_id), method_name,
                                            cysokl::Span<const Variant>(cppArgs.data(), arg_count));
        if (res.failed()) {
            return mapStatus(res.status());
        }
        if (out_result != nullptr) {
            return toCVariant(res.value(), *out_result, resultScratch(), CValue::Owned);
        }
        return CYSIGYR_OK;
#else
        (void)reg;
        (void)type_id;
        (void)method_name;
        (void)args;
        (void)arg_count;
        (void)out_result;
        return CYSIGYR_ERR_NOT_SUPPORTED;
#endif
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_status_t cysigyr_connect_signal(const cysigyr_registry_t* reg, cysigyr_type_id_t type_id, void* instance,
                                        const char* signal_name, cysigyr_signal_callback_t callback, void* user_data,
                                        cysigyr_module_id_t owner_module, cysigyr_connection_id_t* out_connection) noexcept {
    try {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        if (reg == nullptr || instance == nullptr || signal_name == nullptr || callback == nullptr ||
            out_connection == nullptr) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        auto* bridge = new CSignalBridge{callback, user_data};
        auto thunk = [](void* ud, cysokl::Span<const Variant> cppArgs) noexcept {
            auto* b = static_cast<CSignalBridge*>(ud);
            std::array<cysigyr_variant_t, MethodMeta::kMaxParams> cArgs{};
            const size_t n = cppArgs.size() < MethodMeta::kMaxParams ? cppArgs.size() : MethodMeta::kMaxParams;
            for (size_t i = 0; i < n; ++i) {
                // Direct views: the emitted Variants outlive this callback, so each string arg keeps its own bytes.
                (void)toCVariant(cppArgs[i], cArgs[i], nullptr, CValue::Borrowed);
            }
            b->callback(b->userData, cArgs.data(), n);
        };
        auto deleter = [](void* ud) noexcept { delete static_cast<CSignalBridge*>(ud); };
        const ModuleId mod = owner_module != 0 ? ModuleId::fromValue(owner_module) : kDefaultModuleId;
        auto res = asReg(reg)->connectSignal(AnyMutView::fromRaw(instance, TypeId::fromValue(type_id)), signal_name, thunk,
                                             bridge, mod, deleter);
        if (res.failed()) {
            delete bridge;
            return mapStatus(res.status());
        }
        *out_connection = res.value();
        return CYSIGYR_OK;
#else
        (void)reg;
        (void)type_id;
        (void)instance;
        (void)signal_name;
        (void)callback;
        (void)user_data;
        (void)owner_module;
        (void)out_connection;
        return CYSIGYR_ERR_NOT_SUPPORTED;
#endif
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_status_t cysigyr_disconnect_signal(const cysigyr_registry_t* reg, cysigyr_type_id_t type_id, void* instance,
                                           const char* signal_name, cysigyr_connection_id_t connection_id) noexcept {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    if (reg == nullptr || instance == nullptr || signal_name == nullptr) {
        return CYSIGYR_ERR_INVALID_ARG;
    }
    return mapStatus(asReg(reg)->disconnectSignal(AnyMutView::fromRaw(instance, TypeId::fromValue(type_id)),
                                                  signal_name, connection_id));
#else
    (void)reg;
    (void)type_id;
    (void)instance;
    (void)signal_name;
    (void)connection_id;
    return CYSIGYR_ERR_NOT_SUPPORTED;
#endif
}

cysigyr_status_t cysigyr_emit_signal(const cysigyr_registry_t* reg, cysigyr_type_id_t type_id, const void* instance,
                                     const char* signal_name, const cysigyr_variant_t* args, size_t arg_count) noexcept {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    if (reg == nullptr || instance == nullptr || signal_name == nullptr || arg_count > MethodMeta::kMaxParams ||
        (arg_count > 0 && args == nullptr)) {
        return CYSIGYR_ERR_INVALID_ARG;
    }
    std::array<Variant, MethodMeta::kMaxParams> cppArgs{};
    for (size_t i = 0; i < arg_count; ++i) {
        cppArgs[i] = fromCVariant(args[i]);
    }
    return mapStatus(asReg(reg)->emitSignal(AnyView::fromRaw(instance, TypeId::fromValue(type_id)), signal_name,
                                            cysokl::Span<const Variant>(cppArgs.data(), arg_count)));
#else
    (void)reg;
    (void)type_id;
    (void)instance;
    (void)signal_name;
    (void)args;
    (void)arg_count;
    return CYSIGYR_ERR_NOT_SUPPORTED;
#endif
}

cysigyr_callable_t* cysigyr_callable_create(const cysigyr_callable_vtable_t* vtable, void* target) noexcept {
    if (vtable == nullptr || vtable->call == nullptr) {
        if (vtable != nullptr && vtable->destroy != nullptr) {
            vtable->destroy(target);
        }
        return nullptr;
    }
    auto* bridge = new (std::nothrow) CCallableTarget{vtable, target};
    if (bridge == nullptr) {
        if (vtable->destroy != nullptr) {
            vtable->destroy(target);
        }
        return nullptr;
    }
    auto created = ScriptCallable::create(CCallableTarget::kOps, bridge); // destroys the bridge on failure
    if (created.failed()) {
        return nullptr;
    }
    return reinterpret_cast<cysigyr_callable_t*>(created.value().detach());
}

void cysigyr_callable_retain(cysigyr_callable_t* callable) noexcept {
    if (callable != nullptr) {
        static_cast<void>(ScriptCallable::borrow(reinterpret_cast<detail::ScriptCallableBlock*>(callable)).detach());
    }
}

void cysigyr_callable_release(cysigyr_callable_t* callable) noexcept {
    // Adopting the reference and dropping the handle releases it.
    static_cast<void>(ScriptCallable::adopt(reinterpret_cast<detail::ScriptCallableBlock*>(callable)));
}

void cysigyr_callable_invalidate(cysigyr_callable_t* callable) noexcept {
    if (callable != nullptr) {
        reinterpret_cast<detail::ScriptCallableBlock*>(callable)->valid.store(0, std::memory_order_release);
    }
}

bool cysigyr_callable_is_valid(const cysigyr_callable_t* callable) noexcept {
    return callable != nullptr &&
           reinterpret_cast<const detail::ScriptCallableBlock*>(callable)->valid.load(std::memory_order_acquire) != 0;
}

cysigyr_status_t cysigyr_callable_call(const cysigyr_callable_t* callable, const cysigyr_variant_t* args,
                                       size_t arg_count, cysigyr_variant_t* out_result) noexcept {
    try {
        if (callable == nullptr || arg_count > kMaxCallArgs || (arg_count > 0 && args == nullptr)) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        const ScriptCallable handle =
            ScriptCallable::borrow(const_cast<detail::ScriptCallableBlock*>(
                reinterpret_cast<const detail::ScriptCallableBlock*>(callable)));
        std::array<Variant, kMaxCallArgs> cppArgs{};
        for (size_t i = 0; i < arg_count; ++i) {
            cppArgs[i] = fromCVariant(args[i], CValue::Borrowed);
        }
        auto res = handle.call(cysokl::Span<const Variant>(cppArgs.data(), arg_count));
        if (res.failed()) {
            return mapStatus(res.status());
        }
        if (out_result != nullptr) {
            return toCVariant(res.value(), *out_result, resultScratch(), CValue::Owned);
        }
        return CYSIGYR_OK;
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

void cysigyr_variant_release(cysigyr_variant_t* value) noexcept {
    if (value == nullptr) {
        return;
    }
    if (value->kind == CYSIGYR_VARIANT_CALLABLE) {
        cysigyr_callable_release(value->value.callable);
    }
    std::memset(value, 0, sizeof(*value));
    value->kind = CYSIGYR_VARIANT_VOID;
}

cysigyr_status_t cysigyr_export_schema_json(const cysigyr_registry_t* reg, char* buffer, size_t buffer_size,
                                            size_t* out_required_size) noexcept {
    try {
        if (reg == nullptr) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        // The two-step protocol (size query, then copy) would serialize the whole registry twice. The JSON is
        // kept per thread, tagged with the registry and its generation, and reused while the registry is
        // unchanged. The generation is read *before* exporting: a concurrent change makes the tag stale, never
        // the content, so a later call recomputes instead of returning outdated JSON.
        SchemaCache& cache = schemaCache();

        const TypeRegistry* registry = asReg(reg);
        const u64 generation = registry->generation();
        const bool hit = cache.registry == registry && cache.generation == generation && generation != 0;
        if (!hit) {
            cache.json = SchemaExporter::exportJson(*registry);
            cache.registry = registry;
            cache.generation = generation;
        }
        const size_t required = cache.json.size() + 1;
        if (out_required_size != nullptr) {
            *out_required_size = required;
        }
        if (buffer == nullptr || buffer_size < required) {
            return CYSIGYR_ERR_BUFFER_TOO_SMALL; // keep the cache for the follow-up call with a large buffer
        }
        std::memcpy(buffer, cache.json.data(), cache.json.size());
        buffer[cache.json.size()] = '\0';
        // Delivered: release the memory (the schema can be large) instead of keeping it for the thread's life.
        cache = SchemaCache{};
        return CYSIGYR_OK;
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

} // extern "C"
