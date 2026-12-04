/* CySigyr - cysigyr_script_c.h
 * Pure C ABI of the script host (CySigyr::ScriptContract): execution contexts with their own limits, script
 * loading, hot reload, export invocation and ticking, for hosts and tools bound through C (C#, Rust, Zig, Python).
 *
 * Script runtimes are C++ plugins (cysigyr::IScriptRuntime): the C++ side of the engine creates the host and
 * registers its runtimes, then hands the host to C code with cysigyr_script_host_from_cpp(), or C code creates
 * an empty host here and the engine registers runtimes into it through cysigyr_script_host_to_cpp().
 *
 * Part of the CySigyr::CAbi library. When CySigyr is built without script bindings
 * (CYSIGYR_WITH_SCRIPT_BINDINGS=OFF) every function exists and fails with CYSIGYR_ERR_NOT_SUPPORTED (or returns
 * NULL / 0).
 *
 * Copyright (c) 2026 MrMybal CyberAlien - MIT License
 */
#ifndef CYSIGYR_SCRIPT_C_API_H
#define CYSIGYR_SCRIPT_C_API_H

#include "cysigyr/c_api/cysigyr_c.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cysigyr_script_host_t cysigyr_script_host_t;

/* Execution context (cysigyr::ScriptContextId). 0 is the default context. */
typedef uint32_t cysigyr_script_context_t;
#define CYSIGYR_SCRIPT_DEFAULT_CONTEXT 0u

/* cysigyr::HostScriptHandle. All zero = invalid. */
typedef struct cysigyr_script_handle_t {
    uint32_t runtime_index;
    uint32_t generation;
    uint64_t module_handle;
} cysigyr_script_handle_t;

/* cysigyr::ScriptExecutionLimits (0 = unlimited for the numeric budgets). */
typedef struct cysigyr_script_limits_t {
    uint64_t max_instructions;
    uint64_t max_memory_bytes;
    uint64_t max_execution_time_us;
    uint32_t max_call_depth;
    uint8_t allow_file_io;
    uint8_t allow_network;
    uint8_t allow_native_ffi;
    uint8_t reserved; /* 0 */
} cysigyr_script_limits_t;

typedef enum cysigyr_script_source_kind_t {
    CYSIGYR_SCRIPT_TEXT_SOURCE = 0,
    CYSIGYR_SCRIPT_PRECOMPILED_BYTECODE = 1,
    CYSIGYR_SCRIPT_GRAPH_JSON = 2
} cysigyr_script_source_kind_t;

/* cysigyr::ScriptLoadRequest. The bytes are read during the call only. */
typedef struct cysigyr_script_load_request_t {
    const char* virtual_path; /* UTF-8, `virtual_path_length` bytes */
    size_t virtual_path_length;
    const void* payload;
    size_t payload_size;
    int32_t source_kind; /* cysigyr_script_source_kind_t */
    cysigyr_script_context_t context;
    cysigyr_module_id_t owner_module; /* 0 = cysigyr.default */
} cysigyr_script_load_request_t;

/* --- Host lifetime -------------------------------------------------------------------------- */
CYSIGYR_C_EXPORT cysigyr_script_host_t* cysigyr_script_host_create(void) CYSIGYR_C_NOEXCEPT;
/* Shuts the host down (runtimes included) and frees it. Only for hosts made by cysigyr_script_host_create. */
CYSIGYR_C_EXPORT void cysigyr_script_host_destroy(cysigyr_script_host_t* host) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_script_host_initialize(cysigyr_script_host_t* host,
                                                                 cysigyr_registry_t* registry) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT void cysigyr_script_host_shutdown(cysigyr_script_host_t* host) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT bool cysigyr_script_host_is_initialized(const cysigyr_script_host_t* host) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT size_t cysigyr_script_host_runtime_count(const cysigyr_script_host_t* host) CYSIGYR_C_NOEXCEPT;

/* --- Execution contexts --------------------------------------------------------------------- */
/* Limits of the default context (cysigyr::ScriptHost::setLimits). */
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_script_host_set_limits(cysigyr_script_host_t* host,
                                                                 const cysigyr_script_limits_t* limits) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_script_host_set_context_limits(
    cysigyr_script_host_t* host, cysigyr_script_context_t context,
    const cysigyr_script_limits_t* limits) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_script_host_clear_context_limits(cysigyr_script_host_t* host,
                                                                           cysigyr_script_context_t context) CYSIGYR_C_NOEXCEPT;
/* Effective limits of `context` (its own, else the default context's). */
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_script_host_get_context_limits(
    const cysigyr_script_host_t* host, cysigyr_script_context_t context,
    cysigyr_script_limits_t* out_limits) CYSIGYR_C_NOEXCEPT;
/* The presets of cysigyr::ScriptExecutionLimits. */
CYSIGYR_C_EXPORT cysigyr_script_limits_t cysigyr_script_limits_sandboxed(void) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_script_limits_t cysigyr_script_limits_trusted_gameplay(void) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_script_limits_t cysigyr_script_limits_unlimited(void) CYSIGYR_C_NOEXCEPT;

/* --- Scripts -------------------------------------------------------------------------------- */
/* `runtime_name` NULL: the runtime is chosen by the extension of the virtual path. A context other than the
 * default one on a runtime that does not enforce contexts fails with CYSIGYR_ERR_NOT_SUPPORTED. */
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_script_host_load(cysigyr_script_host_t* host,
                                                           const char* runtime_name,
                                                           const cysigyr_script_load_request_t* request,
                                                           cysigyr_script_handle_t* out_handle) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_script_host_hot_reload(cysigyr_script_host_t* host,
                                                                 cysigyr_script_handle_t handle,
                                                                 const cysigyr_script_load_request_t* request) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_script_host_unload(cysigyr_script_host_t* host,
                                                             cysigyr_script_handle_t handle) CYSIGYR_C_NOEXCEPT;
/* Arguments are borrowed; the result follows the rules of cysigyr_c.h (a callable result is owned by the caller,
 * a string result is valid until the next get_field / invoke / callable_call / invoke_export on this thread). */
CYSIGYR_C_EXPORT cysigyr_status_t cysigyr_script_host_invoke_export(cysigyr_script_host_t* host,
                                                                    cysigyr_script_handle_t handle,
                                                                    const char* export_name,
                                                                    const cysigyr_variant_t* args,
                                                                    size_t arg_count,
                                                                    cysigyr_variant_t* out_result) CYSIGYR_C_NOEXCEPT;
CYSIGYR_C_EXPORT void cysigyr_script_host_tick(cysigyr_script_host_t* host, float delta_seconds) CYSIGYR_C_NOEXCEPT;

#ifdef __cplusplus
} /* extern "C" */

namespace cysigyr {
class ScriptHost;
}

/* C++ side of the engine: the C handle of a host it owns (no ownership transfer), and back. */
inline cysigyr_script_host_t* cysigyr_script_host_from_cpp(cysigyr::ScriptHost& host) noexcept {
    return reinterpret_cast<cysigyr_script_host_t*>(&host);
}
inline cysigyr::ScriptHost* cysigyr_script_host_to_cpp(cysigyr_script_host_t* host) noexcept {
    return reinterpret_cast<cysigyr::ScriptHost*>(host);
}
#endif

#endif /* CYSIGYR_SCRIPT_C_API_H */
