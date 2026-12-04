---
id: schema
title: C ABI and schema export
description: Bridge non-C++ consumers and generate deterministic reflection schemas.
section: Public API
parent: architecture
order: 60
revision: 2
---

## Consume the C interface {#c-abi}

Link `CySigyr::CAbi` and include `<cysigyr/c_api/cysigyr_c.h>`. The header uses C99/C11-compatible types and supports external P/Invoke, bindgen, ctypes or other FFI tooling. CySigyr does not generate those language bindings itself.

| Entry points | Purpose |
| --- | --- |
| `cysigyr_global_registry`, `cysigyr_type_id_from_name`, `cysigyr_module_id_from_name` | Obtain registry and identifiers |
| `cysigyr_registry_find_type`, `cysigyr_registry_find_type_by_name` | Find registered types |
| `cysigyr_type_create_instance`, `cysigyr_type_destroy_instance` | Manage instances through their registered type |
| `cysigyr_get_field`, `cysigyr_set_field` | Read and write reflected values |
| `cysigyr_invoke_method`, `cysigyr_invoke_static` | Invoke reflected functions |
| `cysigyr_connect_signal`, `cysigyr_disconnect_signal`, `cysigyr_emit_signal` | Bridge signals |
| `cysigyr_export_schema_json` | Query and copy a registry schema |
| `cysigyr_callable_create`, `_retain`, `_release`, `_invalidate`, `_is_valid`, `_call`, `cysigyr_variant_release` | Pass [callables](doc:scripting#callables) in both directions |
| `cysigyr_script_host_*` (`<cysigyr/c_api/cysigyr_script_c.h>`) | Drive a `ScriptHost`: context limits, load, hot reload, unload, `invoke_export`, `tick` |

A callable in a variant the library writes (an output or a result) is a new reference owned by the caller: release it with `cysigyr_callable_release` or `cysigyr_variant_release`. A callable passed as an argument is borrowed for the call. Calls to an invalidated callable return `CYSIGYR_ERR_INVALID_STATE`. Script runtimes stay C++ plugins: the engine registers them and hands its host to C with `cysigyr_script_host_from_cpp`.

Check returned status codes. C entry points catch internal failures instead of letting C++ exceptions cross the ABI. `cysigyr_variant_t::kind` is an `int32_t` carrying a `cysigyr_variant_kind_t`; preserve the exact C layout in foreign bindings.

## Borrowed strings {#strings}

Strings received by a signal callback are valid only during that callback. String results from `cysigyr_get_field`, `cysigyr_invoke_method` and `cysigyr_invoke_static` remain valid until the next call to one of these functions on the same thread. Copy a string before retaining it or making another such call.

## Export a deterministic schema {#export}

`SchemaExporter::exportJson(registry, options)` produces `.cysigyr.json` content sorted by canonical names and attribute keys. `computeSchemaHash` lets tooling skip regeneration for an unchanged schema. The hash is identical for compact and pretty output.

The C export uses a size-query followed by a copy into a caller-owned buffer. Follow the header's null-termination and required-size contract and handle an insufficient buffer if registration changes between calls. A per-thread cache avoids duplicate serialization while the registry generation remains unchanged.

Optional keys describe script attributes (`"scriptAttributes"`), callable parameters and results (`"callable"`, `"returnCallable"`) and synthetic container types (`"sequence"`, `"map"`).

JSON numbers are locale-independent. Non-finite floating-point values become `null`. External tools can consume schemas for type declarations, editor palettes or interop wrappers; those generators are separate from CySigyr.

## Compare revisions {#diff}

Capture snapshots with `SchemaExporter::captureSnapshot` and compare them with `SchemaExporter::diff`. `hasBreakingChanges()` identifies structural changes such as removals, type layout/base changes, field types/IDs, method signatures or qualifiers, signal signatures and enum values or bit-flags.

Other metadata changes can be reported without being marked breaking. Apply your application's serialization and network compatibility policy in addition to this structural comparison.
