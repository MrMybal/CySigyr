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
- 0.2 callables: `cysigyr_callable_create()` (from a `cysigyr_callable_vtable_t {call, destroy}` with static storage), `cysigyr_callable_retain()`, `cysigyr_callable_release()`, `cysigyr_callable_invalidate()`, `cysigyr_callable_is_valid()`, `cysigyr_callable_call()`, `cysigyr_variant_release()`

### Script host (`cysigyr_script_c.h`, 0.2)

`include/cysigyr/c_api/cysigyr_script_c.h` (also part of `CySigyr::CAbi`) drives a `ScriptHost` from C: `cysigyr_script_host_create` / `_destroy` / `_initialize` / `_shutdown`, the limits of the default context and of every execution context (`_set_limits`, `_set_context_limits`, `_clear_context_limits`, `_get_context_limits`, presets `cysigyr_script_limits_sandboxed` / `_trusted_gameplay` / `_unlimited`), `_load` (by runtime name or by extension), `_hot_reload`, `_unload`, `_invoke_export` and `_tick`. Script runtimes remain C++ plugins: the engine registers them and hands its host to C with `cysigyr_script_host_from_cpp()` (or registers them into a C-created host through `cysigyr_script_host_to_cpp()`). Built without script bindings, every function exists and returns `CYSIGYR_ERR_NOT_SUPPORTED`.

## Deterministic Schema Export (`.cysigyr.json`)

`SchemaExporter::exportJson(registry, options)` produces deterministic RFC 8259 JSON regardless of type registration order (enums and types sorted lexicographically by `canonicalName`, attributes sorted by key), accompanied by a deterministic XXH64 `schemaHash`.

Future code generators (`.d.luau` type definitions, C# interop wrappers, Nodal editor palettes, documentation generators) consume `.cysigyr.json` directly and can skip regeneration whenever `schemaHash` is unchanged.

`SchemaExporter::captureSnapshot` + `SchemaExporter::diff` detect added, removed, and modified types/enums/fields/methods/signals and automatically flag breaking wire/ABI changes (`hasBreakingChanges()`).

Breaking: removals, type `size` / `alignment` / base classes, field type / id / size, a field becoming `ReadOnly`, method signature or `Static` / `Const` qualifier, signal signature, enum value or `isBitFlags`. Other field / method flag changes are reported as non-breaking modifications.

0.2 schema additions (all optional keys, written only when present): `"scriptAttributes"` on enums, types, fields, methods and signals; `"callable": {returnTypeId, paramTypeIds}` on `ScriptFunction` parameters and `"returnCallable"` on methods returning one; `"sequence": {elementTypeId}` / `"map": {keyTypeId, valueTypeId}` on the synthetic container types (`cysokl.Vector<T>`, `cysokl.HashMap<K,V>`), which now appear in the type list.

Numbers are written with `std::to_chars` (independent of the C locale, shortest round-trip); NaN / infinity are written as `null`. The `schemaHash` is always computed over the compact body, so it is identical for pretty and compact exports.

### C ABI value conventions

- `cysigyr_variant_t::kind` is an `int32_t` holding a `cysigyr_variant_kind_t` (fixed size across compilers). Kinds include `VEC2F`, `VEC3F`, `VEC4F`, `QUATF` and `UUID` (16 bytes).
- Every exported function is `noexcept`; internal allocation failures return `CYSIGYR_ERR_INTERNAL` instead of unwinding through C. 0.2: an `InvalidState` status (invalidated callable, uninitialized host) is `CYSIGYR_ERR_INVALID_STATE` (9), formerly `CYSIGYR_ERR_INTERNAL`.
- An object C has no kind for (a struct, a container): as an **argument** of a signal callback or of a C callable, it is a `CYSIGYR_VARIANT_CONST_PTR` to the object, with its `type_id`, valid for the duration of the call; as a **result** (`cysigyr_get_field`, `cysigyr_invoke_method`, `cysigyr_invoke_static`, `cysigyr_callable_call`, `cysigyr_script_host_invoke_export`), the call returns `CYSIGYR_ERR_NOT_SUPPORTED` and `type_id` names the type. The method has run by then: pass a NULL `out_result` when its result is not wanted.
- A C++ parameter of type `T&` takes a `CYSIGYR_VARIANT_PTR` to an object of exactly that type (`type_id`, e.g. `cysigyr_type_id_from_name("f64")` for a `double*`), which the method writes to. Any other kind, `CYSIGYR_VARIANT_CONST_PTR` included, is `CYSIGYR_ERR_INVALID_ARG`.
- `cysigyr_enum_from_string` also reads decimal numbers: an enumerator's, or for flags any bits the enum can hold, alone or with names (`"A | 8"`), as the C++ `EnumMeta::formatValue` writes the bits without a name.
- Callables (`CYSIGYR_VARIANT_CALLABLE`, `value.callable`): a callable in a variant the library **writes** (`out_value`, `out_result`) is a new reference owned by the caller (release it with `cysigyr_callable_release` or `cysigyr_variant_release`); a callable in a variant the library **reads** (arguments) is borrowed for the call. Calling an invalidated callable returns `CYSIGYR_ERR_INVALID_STATE`.
- String lifetimes: signal callback arguments point into the emitted values and are valid for the duration of the callback; `cysigyr_get_field` / `cysigyr_invoke_method` / `cysigyr_invoke_static` string results are valid until the next call to one of these functions on the same thread.
