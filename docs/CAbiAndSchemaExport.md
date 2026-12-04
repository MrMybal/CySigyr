# C ABI (`cysigyr_c.h`) & Schema Export (`.cysigyr.json`)

## Pure C99/C11 ABI (`CySigyr::CAbi`)

`include/cysigyr/c_api/cysigyr_c.h` is a pure C header (`<stdbool.h>`, `<stddef.h>`, `<stdint.h>` only) suitable for direct P/Invoke (C#), `bindgen` (Rust), `@cImport` (Zig), `ctypes`/`cffi` (Python), or WASM host bridges.

Key entry points:
- `cysigyr_registry_create()`, `cysigyr_install_global_registry()`, `cysigyr_registry_register_static_declarations()`, `cysigyr_registry_destroy()` (the host owns the registry; destroying it also uninstalls it)
- `cysigyr_global_registry()` (NULL while no registry is installed), `cysigyr_type_id_from_name()`, `cysigyr_module_id_from_name()`
- `cysigyr_release_thread_buffers()` (frees the calling thread's string and schema buffers; call it before the host stops)
- `cysigyr_registry_find_type()`, `cysigyr_registry_find_type_by_name()`, `cysigyr_registry_is_derived_from()`, `cysigyr_registry_unregister_module()`
- `cysigyr_type_create_instance()`, `cysigyr_type_destroy_instance()`
- `cysigyr_get_field()`, `cysigyr_set_field()`
- `cysigyr_invoke_method()`, `cysigyr_invoke_static()`
- `cysigyr_connect_signal()`, `cysigyr_disconnect_signal()`, `cysigyr_emit_signal()`
- `cysigyr_enum_to_string()`, `cysigyr_enum_from_string()`
- `cysigyr_export_schema_json()` (two-step buffer size query; the JSON is serialized once and cached per thread between the two calls, regenerated if the registry changed in between)

## Deterministic Schema Export (`.cysigyr.json`)

`SchemaExporter::exportJson(registry, options)` produces deterministic RFC 8259 JSON regardless of type registration order (enums and types sorted lexicographically by `canonicalName`, attributes sorted by key), accompanied by a deterministic XXH64 `schemaHash`.

Future code generators (`.d.luau` type definitions, C# interop wrappers, Nodal editor palettes, documentation generators) consume `.cysigyr.json` directly and can skip regeneration whenever `schemaHash` is unchanged.

`SchemaExporter::captureSnapshot` + `SchemaExporter::diff` detect added, removed, and modified types/enums/fields/methods/signals and automatically flag breaking wire/ABI changes (`hasBreakingChanges()`).

Breaking: removals, type `size` / `alignment` / base classes, field type / id / size, a field becoming `ReadOnly`, method signature or `Static` / `Const` qualifier, signal signature, enum value or `isBitFlags`. Other field / method flag changes are reported as non-breaking modifications.

Numbers are written with `std::to_chars` (independent of the C locale, shortest round-trip); NaN / infinity are written as `null`. The `schemaHash` is always computed over the compact body, so it is identical for pretty and compact exports.

### C ABI value conventions

- `cysigyr_variant_t::kind` is an `int32_t` holding a `cysigyr_variant_kind_t` (fixed size across compilers). Kinds include `VEC2F`, `VEC3F`, `VEC4F`, `QUATF` and `UUID` (16 bytes).
- Every exported function is `noexcept`; internal allocation failures return `CYSIGYR_ERR_INTERNAL` instead of unwinding through C.
- String lifetimes: signal callback arguments point into the emitted values and are valid for the duration of the callback; `cysigyr_get_field` / `cysigyr_invoke_method` / `cysigyr_invoke_static` string results are valid until the next call to one of these functions on the same thread.
