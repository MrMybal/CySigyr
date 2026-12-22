// CySigyr - cysigyr_script_c.cpp
// Pure C ABI of the script host (cysigyr_script_c.h), backed by CySigyr::ScriptContract.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/c_api/cysigyr_script_c.h"

#include "CAbiInternal.h"

#include "cysigyr/core/Config.h"

#if CYSIGYR_WITH_SCRIPT_BINDINGS
#include "cysigyr/script/ScriptHost.h"

#include <array>
#include <cstddef>
#include <new>
#include <span>
#endif

#if CYSIGYR_WITH_SCRIPT_BINDINGS

namespace {

using namespace cysigyr;
using namespace cysigyr::cabi;

[[nodiscard]] ScriptHost* asHost(cysigyr_script_host_t* h) noexcept { return reinterpret_cast<ScriptHost*>(h); }
[[nodiscard]] const ScriptHost* asHost(const cysigyr_script_host_t* h) noexcept {
    return reinterpret_cast<const ScriptHost*>(h);
}

[[nodiscard]] ScriptLimits fromCLimits(const cysigyr_script_limits_t& c) noexcept {
    ScriptLimits l{};
    l.maxInstructions = c.max_instructions;
    l.maxMemoryBytes = static_cast<usize>(c.max_memory_bytes);
    l.maxExecutionTimeUs = c.max_execution_time_us;
    l.maxCallDepth = c.max_call_depth;
    l.allowFileIo = c.allow_file_io != 0;
    l.allowNetwork = c.allow_network != 0;
    l.allowNativeFfi = c.allow_native_ffi != 0;
    return l;
}

[[nodiscard]] cysigyr_script_limits_t toCLimits(const ScriptLimits& l) noexcept {
    cysigyr_script_limits_t c{};
    c.max_instructions = l.maxInstructions;
    c.max_memory_bytes = static_cast<uint64_t>(l.maxMemoryBytes);
    c.max_execution_time_us = l.maxExecutionTimeUs;
    c.max_call_depth = l.maxCallDepth;
    c.allow_file_io = l.allowFileIo ? 1 : 0;
    c.allow_network = l.allowNetwork ? 1 : 0;
    c.allow_native_ffi = l.allowNativeFfi ? 1 : 0;
    return c;
}

/// Validates and converts a C load request. The views point into the caller's bytes.
[[nodiscard]] bool fromCRequest(const cysigyr_script_load_request_t* c, ScriptLoadRequest& out) noexcept {
    if (c == nullptr || (c->virtual_path == nullptr && c->virtual_path_length != 0) ||
        (c->payload == nullptr && c->payload_size != 0) || c->source_kind < CYSIGYR_SCRIPT_TEXT_SOURCE ||
        c->source_kind > CYSIGYR_SCRIPT_GRAPH_JSON) {
        return false;
    }
    out.virtualPath = std::string_view(c->virtual_path != nullptr ? c->virtual_path : "", c->virtual_path_length);
    out.payload = cysokl::ByteSpan(static_cast<const std::byte*>(c->payload), c->payload_size);
    out.kind = static_cast<ScriptSourceKind>(c->source_kind);
    out.context = c->context;
    out.ownerModule = c->owner_module != 0 ? ModuleId::fromValue(c->owner_module) : kDefaultModuleId;
    return true;
}

[[nodiscard]] HostScriptHandle fromCHandle(cysigyr_script_handle_t h) noexcept {
    return HostScriptHandle{h.runtime_index, h.generation, ScriptModuleHandle(h.module_handle)};
}

} // namespace

extern "C" {

cysigyr_script_host_t* cysigyr_script_host_create(void) noexcept {
    return reinterpret_cast<cysigyr_script_host_t*>(new (std::nothrow) ScriptHost());
}

void cysigyr_script_host_destroy(cysigyr_script_host_t* host) noexcept { delete asHost(host); }

cysigyr_status_t cysigyr_script_host_initialize(cysigyr_script_host_t* host, cysigyr_registry_t* registry) noexcept {
    try {
        if (host == nullptr || registry == nullptr) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        return mapStatus(asHost(host)->initialize(*reinterpret_cast<TypeRegistry*>(registry)));
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

void cysigyr_script_host_shutdown(cysigyr_script_host_t* host) noexcept {
    if (host != nullptr) {
        asHost(host)->shutdown();
    }
}

bool cysigyr_script_host_is_initialized(const cysigyr_script_host_t* host) noexcept {
    return host != nullptr && asHost(host)->isInitialized();
}

size_t cysigyr_script_host_runtime_count(const cysigyr_script_host_t* host) noexcept {
    return host != nullptr ? asHost(host)->runtimeCount() : 0;
}

cysigyr_status_t cysigyr_script_host_set_limits(cysigyr_script_host_t* host,
                                                const cysigyr_script_limits_t* limits) noexcept {
    if (host == nullptr || limits == nullptr) {
        return CYSIGYR_ERR_INVALID_ARG;
    }
    asHost(host)->setLimits(fromCLimits(*limits));
    return CYSIGYR_OK;
}

cysigyr_status_t cysigyr_script_host_set_context_limits(cysigyr_script_host_t* host, cysigyr_script_context_t context,
                                                        const cysigyr_script_limits_t* limits) noexcept {
    try {
        if (host == nullptr || limits == nullptr) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        asHost(host)->setContextLimits(context, fromCLimits(*limits));
        return CYSIGYR_OK;
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_status_t cysigyr_script_host_clear_context_limits(cysigyr_script_host_t* host,
                                                          cysigyr_script_context_t context) noexcept {
    if (host == nullptr) {
        return CYSIGYR_ERR_INVALID_ARG;
    }
    asHost(host)->clearContextLimits(context);
    return CYSIGYR_OK;
}

cysigyr_status_t cysigyr_script_host_get_context_limits(const cysigyr_script_host_t* host,
                                                        cysigyr_script_context_t context,
                                                        cysigyr_script_limits_t* out_limits) noexcept {
    try {
        if (host == nullptr || out_limits == nullptr) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        *out_limits = toCLimits(asHost(host)->contextLimits(context));
        return CYSIGYR_OK;
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_script_limits_t cysigyr_script_limits_sandboxed(void) noexcept {
    return toCLimits(ScriptLimits::sandboxed());
}

cysigyr_script_limits_t cysigyr_script_limits_trusted_gameplay(void) noexcept {
    return toCLimits(ScriptLimits::trustedGameplay());
}

cysigyr_script_limits_t cysigyr_script_limits_unlimited(void) noexcept {
    return toCLimits(ScriptLimits::unlimited());
}

cysigyr_status_t cysigyr_script_host_load(cysigyr_script_host_t* host, const char* runtime_name,
                                          const cysigyr_script_load_request_t* request,
                                          cysigyr_script_handle_t* out_handle) noexcept {
    try {
        ScriptLoadRequest req{};
        if (host == nullptr || out_handle == nullptr || !fromCRequest(request, req)) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        auto res = runtime_name != nullptr ? asHost(host)->loadScript(runtime_name, req)
                                           : asHost(host)->loadScriptAuto(req);
        if (res.failed()) {
            return mapStatus(res.status());
        }
        const HostScriptHandle h = res.value();
        *out_handle = cysigyr_script_handle_t{h.runtimeIndex, h.generation, h.moduleHandle.value()};
        return CYSIGYR_OK;
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_status_t cysigyr_script_host_hot_reload(cysigyr_script_host_t* host, cysigyr_script_handle_t handle,
                                                const cysigyr_script_load_request_t* request) noexcept {
    try {
        ScriptLoadRequest req{};
        if (host == nullptr || !fromCRequest(request, req)) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        return mapStatus(asHost(host)->hotReloadScript(fromCHandle(handle), req));
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_status_t cysigyr_script_host_unload(cysigyr_script_host_t* host, cysigyr_script_handle_t handle) noexcept {
    try {
        if (host == nullptr) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        return mapStatus(asHost(host)->unloadScript(fromCHandle(handle)));
    } catch (...) {
        return CYSIGYR_ERR_INTERNAL;
    }
}

cysigyr_status_t cysigyr_script_host_invoke_export(cysigyr_script_host_t* host, cysigyr_script_handle_t handle,
                                                   const char* export_name, const cysigyr_variant_t* args,
                                                   size_t arg_count, cysigyr_variant_t* out_result) noexcept {
    try {
        if (host == nullptr || export_name == nullptr || arg_count > kMaxCallArgs || (arg_count > 0 && args == nullptr)) {
            return CYSIGYR_ERR_INVALID_ARG;
        }
        std::array<Variant, kMaxCallArgs> cppArgs{};
        for (size_t i = 0; i < arg_count; ++i) {
            cppArgs[i] = fromCVariant(args[i], CValue::Borrowed);
        }
        auto res = asHost(host)->invokeExport(fromCHandle(handle), export_name,
                                              cysokl::Span<const Variant>(cppArgs.data(), arg_count));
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

void cysigyr_script_host_tick(cysigyr_script_host_t* host, float delta_seconds) noexcept {
    if (host == nullptr) {
        return;
    }
    try {
        asHost(host)->tick(delta_seconds);
    } catch (...) {
        // C++ exceptions never cross the C boundary.
    }
}

} // extern "C"

#else // !CYSIGYR_WITH_SCRIPT_BINDINGS: same symbols, NOT_SUPPORTED

extern "C" {

cysigyr_script_host_t* cysigyr_script_host_create(void) noexcept { return nullptr; }
void cysigyr_script_host_destroy(cysigyr_script_host_t*) noexcept {}
cysigyr_status_t cysigyr_script_host_initialize(cysigyr_script_host_t*, cysigyr_registry_t*) noexcept {
    return CYSIGYR_ERR_NOT_SUPPORTED;
}
void cysigyr_script_host_shutdown(cysigyr_script_host_t*) noexcept {}
bool cysigyr_script_host_is_initialized(const cysigyr_script_host_t*) noexcept { return false; }
size_t cysigyr_script_host_runtime_count(const cysigyr_script_host_t*) noexcept { return 0; }
cysigyr_status_t cysigyr_script_host_set_limits(cysigyr_script_host_t*, const cysigyr_script_limits_t*) noexcept {
    return CYSIGYR_ERR_NOT_SUPPORTED;
}
cysigyr_status_t cysigyr_script_host_set_context_limits(cysigyr_script_host_t*, cysigyr_script_context_t,
                                                        const cysigyr_script_limits_t*) noexcept {
    return CYSIGYR_ERR_NOT_SUPPORTED;
}
cysigyr_status_t cysigyr_script_host_clear_context_limits(cysigyr_script_host_t*, cysigyr_script_context_t) noexcept {
    return CYSIGYR_ERR_NOT_SUPPORTED;
}
cysigyr_status_t cysigyr_script_host_get_context_limits(const cysigyr_script_host_t*, cysigyr_script_context_t,
                                                        cysigyr_script_limits_t*) noexcept {
    return CYSIGYR_ERR_NOT_SUPPORTED;
}
cysigyr_script_limits_t cysigyr_script_limits_sandboxed(void) noexcept { return cysigyr_script_limits_t{}; }
cysigyr_script_limits_t cysigyr_script_limits_trusted_gameplay(void) noexcept { return cysigyr_script_limits_t{}; }
cysigyr_script_limits_t cysigyr_script_limits_unlimited(void) noexcept { return cysigyr_script_limits_t{}; }
cysigyr_status_t cysigyr_script_host_load(cysigyr_script_host_t*, const char*, const cysigyr_script_load_request_t*,
                                          cysigyr_script_handle_t*) noexcept {
    return CYSIGYR_ERR_NOT_SUPPORTED;
}
cysigyr_status_t cysigyr_script_host_hot_reload(cysigyr_script_host_t*, cysigyr_script_handle_t,
                                                const cysigyr_script_load_request_t*) noexcept {
    return CYSIGYR_ERR_NOT_SUPPORTED;
}
cysigyr_status_t cysigyr_script_host_unload(cysigyr_script_host_t*, cysigyr_script_handle_t) noexcept {
    return CYSIGYR_ERR_NOT_SUPPORTED;
}
cysigyr_status_t cysigyr_script_host_invoke_export(cysigyr_script_host_t*, cysigyr_script_handle_t, const char*,
                                                   const cysigyr_variant_t*, size_t, cysigyr_variant_t*) noexcept {
    return CYSIGYR_ERR_NOT_SUPPORTED;
}
void cysigyr_script_host_tick(cysigyr_script_host_t*, float) noexcept {}

} // extern "C"

#endif
