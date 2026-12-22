/* CySigyr - cysigyr_c.h
 * Pure C99/C11 stable ABI for external bindings (C#, Rust, Zig, Python, WASM, C plugins).
 *
 * Copyright (c) 2026 MrMybal CyberAlien - MIT License
 */
#ifndef CYSIGYR_C_API_H
#define CYSIGYR_C_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(CYSIGYR_SHARED)
#if defined(_WIN32)
#if defined(CYSIGYR_CABI_BUILDING)
#define CYSIGYR_C_EXPORT __declspec(dllexport)
#else
#define CYSIGYR_C_EXPORT __declspec(dllimport)
#endif
#else
#define CYSIGYR_C_EXPORT __attribute__((visibility("default")))
#endif
#else
#define CYSIGYR_C_EXPORT
#endif

/* Every entry point is noexcept in C++: C++ exceptions never cross the C boundary (they are caught and
 * reported as CYSIGYR_ERR_INTERNAL / null / 0). */
#ifdef __cplusplus
#define CYSIGYR_C_NOEXCEPT noexcept
#else
#define CYSIGYR_C_NOEXCEPT
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef uint64_t cysigyr_type_id_t;
typedef uint64_t cysigyr_module_id_t;
typedef uint32_t cysigyr_field_id_t;
typedef uint64_t cysigyr_connection_id_t;

typedef struct cysigyr_registry_t cysigyr_registry_t;
typedef struct cysigyr_type_t cysigyr_type_t;
typedef struct cysigyr_enum_t cysigyr_enum_t;
/* Reference-counted function value (cysigyr::ScriptCallable): a script closure or a host function. */
typedef struct cysigyr_callable_t cysigyr_callable_t;

typedef enum cysigyr_status_t {
    CYSIGYR_OK = 0,
    CYSIGYR_ERR_INVALID_ARG = 1,
    CYSIGYR_ERR_NOT_FOUND = 2,
    CYSIGYR_ERR_ALREADY_EXISTS = 3,
    CYSIGYR_ERR_PERMISSION_DENIED = 4,
    CYSIGYR_ERR_OUT_OF_RANGE = 5,
    CYSIGYR_ERR_NOT_SUPPORTED = 6,
    CYSIGYR_ERR_BUFFER_TOO_SMALL = 7,
    CYSIGYR_ERR_INTERNAL = 8,
    /* 0.2: the object is no longer usable (invalidated callable, uninitialized script host). Reported as
     * CYSIGYR_ERR_INTERNAL by 0.1. */
    CYSIGYR_ERR_INVALID_STATE = 9
} cysigyr_status_t;

typedef enum cysigyr_variant_kind_t {
    CYSIGYR_VARIANT_VOID = 0,
    CYSIGYR_VARIANT_BOOL = 1,
    CYSIGYR_VARIANT_I64 = 2,
    CYSIGYR_VARIANT_U64 = 3,
    CYSIGYR_VARIANT_F32 = 4,
    CYSIGYR_VARIANT_F64 = 5,
    CYSIGYR_VARIANT_STRING = 6,
    CYSIGYR_VARIANT_VEC3F = 7,
    CYSIGYR_VARIANT_DVEC3 = 8,
    CYSIGYR_VARIANT_ENUM = 9,
    CYSIGYR_VARIANT_PTR = 10,
    CYSIGYR_VARIANT_CONST_PTR = 11,
    CYSIGYR_VARIANT_ENTITY_HANDLE = 12,
    CYSIGYR_VARIANT_VEC2F = 13,
    CYSIGYR_VARIANT_VEC4F = 14,
    CYSIGYR_VARIANT_QUATF = 15,
    CYSIGYR_VARIANT_UUID = 16,
    /* 0.2: `value.callable`. See "Callables" below for the ownership rules. */
    CYSIGYR_VARIANT_CALLABLE = 17
    /* Objects with no kind here (a struct, a container, ...):
     *  - as an argument (signal callback, callable): CYSIGYR_VARIANT_CONST_PTR to the object, `type_id` its TypeId,
     *    valid for the duration of the call;
     *  - as a result (get_field, invoke, callable_call, invoke_export): CYSIGYR_ERR_NOT_SUPPORTED, `*out_result` VOID
     *    with `type_id` set to the TypeId of the object. The method has run: pass NULL when its result is not wanted. */
} cysigyr_variant_kind_t;

typedef struct cysigyr_vec3f_t {
    float x;
    float y;
    float z;
} cysigyr_vec3f_t;

typedef struct cysigyr_vec2f_t {
    float x;
    float y;
} cysigyr_vec2f_t;

typedef struct cysigyr_vec4f_t {
    float x;
    float y;
    float z;
    float w;
} cysigyr_vec4f_t;

typedef struct cysigyr_dvec3_t {
    double x;
    double y;
    double z;
} cysigyr_dvec3_t;

typedef struct cysigyr_string_view_t {
    const char* data;
    size_t length;
} cysigyr_string_view_t;

/* String lifetime (`value.str`, never owned by the caller, not necessarily NUL-terminated beyond `length`):
 *  - signal callback arguments: valid for the duration of the callback;
 *  - cysigyr_get_field / cysigyr_invoke_method / cysigyr_invoke_static results: valid until the next call to one
 *    of these three functions on the same thread (copy the bytes to keep them). */
typedef struct cysigyr_variant_t {
    int32_t kind; /* cysigyr_variant_kind_t, stored with a fixed size for ABI stability */
    cysigyr_type_id_t type_id;
    union {
        bool b;
        int64_t i64;
        uint64_t u64;
        float f32;
        double f64;
        cysigyr_string_view_t str;
        cysigyr_vec2f_t vec2f;
        cysigyr_vec3f_t vec3f;
        cysigyr_vec4f_t vec4f; /* also used by CYSIGYR_VARIANT_QUATF (x, y, z, w) */
        cysigyr_dvec3_t dvec3;
        uint8_t uuid[16];      /* big-endian RFC 4122 bytes */
        void* ptr;
        const void* const_ptr;
        cysigyr_callable_t* callable; /* CYSIGYR_VARIANT_CALLABLE */
    } value;
} cysigyr_variant_t;

typedef void (*cysigyr_signal_callback_t)(void* user_data, const cysigyr_variant_t* args, size_t arg_count);

/* Behaviour of a callable implemented in C (or in a language bound through C). Must outlive every callable made
 * with it (static storage). `call` receives borrowed arguments (valid for the call) and writes its result into
 * `*out_result` (pre-set to VOID): a string result is copied before `call`'s caller returns, a callable result
 * transfers one reference. `destroy` (may be NULL) runs once, when the last reference is released. */
typedef struct cysigyr_callable_vtable_t {
    cysigyr_status_t (*call)(void* target, const cysigyr_variant_t* args, size_t arg_count,
                             cysigyr_variant_t* out_result);
    void (*destroy)(void* target);
} cysigyr_callable_vtable_t;

/* --- Version & Stable XXH64 Identifiers ----------------------------------------------------- */
CYSIGYR_C_EXPORT const char* cysigyr_version_string(void) CYSIGYR_C_NOEXCEPT;
/* Frees the calling thread's buffers (last returned string, pending schema JSON): call it when the thread is
 * done with the C ABI, e.g. when the host stops, so that nothing stays allocated. Strings returned earlier on
 * this thread become invalid. Calling it again, or with nothing held, is harmless. */
CYSIGYR_C_EXPORT void cysigyr_release_thread_buffers(void) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_type_id_t cysigyr_type_id_from_name(const char* canonical_name) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_module_id_t cysigyr_module_id_from_name(const char* module_name) CYSIGYR_C_NOEXCEPT;

/* --- Registry Lookup & Hot-Reload Lifecycle ------------------------------------------------- */
/* The library never owns a registry: the host creates one, installs it as the global registry, registers the
 * static CYSIGYR_REFLECT declarations into it, and destroys it when it stops (destroying it also uninstalls it).
 * cysigyr_global_registry() returns NULL while none is installed. */
CYSIGYR_C_EXPORT cysigyr_registry_t* cysigyr_registry_create(void) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT void cysigyr_registry_destroy(cysigyr_registry_t* reg) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT void cysigyr_install_global_registry(cysigyr_registry_t* reg) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_registry_register_static_declarations(cysigyr_registry_t* reg) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_registry_t* cysigyr_global_registry(void) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_registry_type_count(const cysigyr_registry_t* reg) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_registry_enum_count(const cysigyr_registry_t* reg) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT const cysigyr_type_t* cysigyr_registry_find_type(const cysigyr_registry_t* reg,
                                                                  cysigyr_type_id_t type_id) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT const cysigyr_type_t* cysigyr_registry_find_type_by_name(const cysigyr_registry_t* reg,
                                                                          const char* canonical_name) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT const cysigyr_enum_t* cysigyr_registry_find_enum(const cysigyr_registry_t* reg,
                                                                  cysigyr_type_id_t enum_id) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT const cysigyr_enum_t* cysigyr_registry_find_enum_by_name(const cysigyr_registry_t* reg,
                                                                          const char* canonical_name) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT bool cysigyr_registry_is_derived_from(const cysigyr_registry_t* reg,
                                                       cysigyr_type_id_t derived_id,
                                                       cysigyr_type_id_t base_id) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_registry_unregister_module(cysigyr_registry_t* reg,
                                                           cysigyr_module_id_t module_id) CYSIGYR_C_NOEXCEPT;

/* --- Type & Enum Introspection + Factory ---------------------------------------------------- */
CYSIGYR_C_EXPORT cysigyr_type_id_t cysigyr_type_id(const cysigyr_type_t* type) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT const char* cysigyr_type_name(const cysigyr_type_t* type) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_type_size(const cysigyr_type_t* type) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_type_alignment(const cysigyr_type_t* type) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_type_field_count(const cysigyr_type_t* type) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT const char* cysigyr_type_field_name(const cysigyr_type_t* type, size_t index) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_field_id_t cysigyr_type_field_id(const cysigyr_type_t* type, size_t index) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_type_method_count(const cysigyr_type_t* type) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT const char* cysigyr_type_method_name(const cysigyr_type_t* type, size_t index) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_type_signal_count(const cysigyr_type_t* type) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT const char* cysigyr_type_signal_name(const cysigyr_type_t* type, size_t index) CYSIGYR_C_NOEXCEPT;

CYSIGYR_C_EXPORT void* cysigyr_type_create_instance(const cysigyr_type_t* type) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT void cysigyr_type_destroy_instance(const cysigyr_type_t* type, void* instance) CYSIGYR_C_NOEXCEPT;

CYSIGYR_C_EXPORT const char* cysigyr_enum_to_string(const cysigyr_enum_t* e, int64_t value) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_enum_from_string(const cysigyr_enum_t* e,
                                                           const char* name,
                                                           int64_t* out_value) CYSIGYR_C_NOEXCEPT;

/* --- Field Read / Write --------------------------------------------------------------------- */
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_get_field(const cysigyr_registry_t* reg,
                                                    cysigyr_type_id_t type_id,
                                                    const void* instance,
                                                    const char* field_name,
                                                    cysigyr_variant_t* out_value) CYSIGYR_C_NOEXCEPT;

CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_set_field(const cysigyr_registry_t* reg,
                                                    cysigyr_type_id_t type_id,
                                                    void* instance,
                                                    const char* field_name,
                                                    const cysigyr_variant_t* value) CYSIGYR_C_NOEXCEPT;

/* --- Method Invocation ---------------------------------------------------------------------- */
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_invoke_method(const cysigyr_registry_t* reg,
                                                        cysigyr_type_id_t type_id,
                                                        void* instance,
                                                        const char* method_name,
                                                        const cysigyr_variant_t* args,
                                                        size_t arg_count,
                                                        cysigyr_variant_t* out_result) CYSIGYR_C_NOEXCEPT;

CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_invoke_static(const cysigyr_registry_t* reg,
                                                        cysigyr_type_id_t type_id,
                                                        const char* method_name,
                                                        const cysigyr_variant_t* args,
                                                        size_t arg_count,
                                                        cysigyr_variant_t* out_result) CYSIGYR_C_NOEXCEPT;

/* --- Signals -------------------------------------------------------------------------------- */
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_connect_signal(const cysigyr_registry_t* reg,
                                                         cysigyr_type_id_t type_id,
                                                         void* instance,
                                                         const char* signal_name,
                                                         cysigyr_signal_callback_t callback,
                                                         void* user_data,
                                                         cysigyr_module_id_t owner_module,
                                                         cysigyr_connection_id_t* out_connection) CYSIGYR_C_NOEXCEPT;

CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_disconnect_signal(const cysigyr_registry_t* reg,
                                                            cysigyr_type_id_t type_id,
                                                            void* instance,
                                                            const char* signal_name,
                                                            cysigyr_connection_id_t connection_id) CYSIGYR_C_NOEXCEPT;

CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_emit_signal(const cysigyr_registry_t* reg,
                                                      cysigyr_type_id_t type_id,
                                                      const void* instance,
                                                      const char* signal_name,
                                                      const cysigyr_variant_t* args,
                                                      size_t arg_count) CYSIGYR_C_NOEXCEPT;

/* --- Callables (0.2) -------------------------------------------------------------------------- */
/* Ownership: a callable in a variant the library WRITES (`out_value`, `out_result`) is a new reference owned by
 * the caller: release it with cysigyr_callable_release (or cysigyr_variant_release). A callable in a variant the
 * caller PASSES (`args`, `value`) or receives in a signal callback is borrowed: the library takes its own
 * reference when it keeps it. A callable belongs to the module that created it: a runtime invalidates its
 * callables when the script dies; calls then fail with CYSIGYR_ERR_INVALID_STATE. */

/* New callable holding one reference, or NULL (out of memory, NULL vtable or call; `destroy` is then called). */
CYSIGYR_C_EXPORT cysigyr_callable_t* cysigyr_callable_create(const cysigyr_callable_vtable_t* vtable,
                                                             void* target) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT void cysigyr_callable_retain(cysigyr_callable_t* callable) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT void cysigyr_callable_release(cysigyr_callable_t* callable) CYSIGYR_C_NOEXCEPT;
/* Every later call fails with CYSIGYR_ERR_INVALID_STATE. Does not wait for a call in flight. */
CYSIGYR_C_EXPORT void cysigyr_callable_invalidate(cysigyr_callable_t* callable) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT bool cysigyr_callable_is_valid(const cysigyr_callable_t* callable) CYSIGYR_C_NOEXCEPT;
/* Calls `callable`. A string result is valid until the next get_field / invoke / callable_call on this thread. */
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_callable_call(const cysigyr_callable_t* callable,
                                                        const cysigyr_variant_t* args,
                                                        size_t arg_count,
                                                        cysigyr_variant_t* out_result) CYSIGYR_C_NOEXCEPT;
/* Releases what `*value` owns (a callable reference) and resets it to VOID. Harmless on any other kind. */
CYSIGYR_C_EXPORT void cysigyr_variant_release(cysigyr_variant_t* value) CYSIGYR_C_NOEXCEPT;

/* --- Schema JSON Export --------------------------------------------------------------------- */
/* Writes NUL-terminated .cysigyr.json into `buffer` if `buffer_size` is large enough.
 * Always writes the required byte count (including NUL) into `*out_required_size` if non-null.
 * Two-step use (size query with buffer == NULL, then copy) serializes the registry only once: the JSON is
 * cached per thread until it is copied out, and regenerated if the registry changed in between. */
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_export_schema_json(const cysigyr_registry_t* reg,
                                                             char* buffer,
                                                             size_t buffer_size,
                                                             size_t* out_required_size) CYSIGYR_C_NOEXCEPT;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* CYSIGYR_C_API_H */
