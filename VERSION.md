# CySigyr Version History

Current library version: **0.1.0**, **in development**. The source tree also includes the changes listed under Unreleased. [Français](VERSION.fr.md).

## Unreleased

Fixes and optimizations to reflection, schema export and scripting lifecycle.

- Added: complete English/French offline manual generated with CyDoc 0.2.0 and installed with the CMake package.
- Updated: bilingual README, translated version notes, portable CySokl discovery (`--cysokl-prefix` / `CYSOKL_PREFIX`) and Windows presets.
- Corrected: runtime documentation distinguishes `IScriptRuntime` module invalidation from registry listener type notifications.

- Fixed: `Signal` re-entrancy use-after-free (deferred slot removal, no snapshot allocation).
- Fixed: C ABI signal callbacks with several string arguments; documented string lifetimes; all entry points `noexcept` with internal-error status; `kind` is `int32_t`; new `VEC2F`, `VEC4F`, `QUATF`, `UUID` kinds.
- Fixed: static registrars no longer unregister a type owned by another module (owner-checked `unregisterType/Enum(id, module)`, `staticRegistrationFailures()`).
- Fixed: owner type checks in `FieldMeta`, `MethodMeta`, `SignalMeta`.
- Fixed: `Variant` OwnedString views, `Variant(T*)` → bool conversion (now deleted), non-fixed-width integers (`long`, `long long`).
- Fixed: locale-dependent / invalid schema JSON numbers; complete schema diff (layout, bases, flags, bit-flags).
- Fixed: `field<&Derived::inheritedMember>` compilation; one prototype per `TypeBuilder` instead of two static instances per field.
- Changed: `TypeRegistry` keeps metadata in `shared_ptr` (lookup results keep it alive), notifies `onTypeUnregistered`; new by-id dispatch (`FieldId`, `MethodId`).
- Optimized: `cysigyr_export_schema_json` serializes the registry once across its size-query and copy calls (per-thread cache keyed by registry + generation; never stale): -46 % on a 626 KB schema.
- Added: `TypeRegistry::generation()` (process-unique value that changes on every registered-set modification).
- Optimized: inheritance-aware lookups use a cached flattened per-type member index (one hash probe whatever the hierarchy depth; rebuilt lazily after any type registration change). Inherited `getField` -32 %, `setField` -38 %, `invoke` -18 %, `castToBase` -26 % (MSVC Release).
- Changed: `ScriptHost` calls runtimes outside its locks (no re-entrancy deadlock), keeps handle generations across `shutdown`, `runtimeNames()` returns `std::string`.
- Changed: single process-wide signal connection id counter exported by Core.
- Changed: `FieldId(u32)` is `explicit`; `TypeId::of<T>()` is a compile-time constant.
- Added: link-time ABI guard for mismatched `CYSIGYR_WITH_*` flags (`AbiGuard.h`).

## 0.1.0 (2026-12-03)

Initial release of CySigyr — standalone C++20 unified reflection & multi-runtime scripting contract library for Cyngine.

- Total & granular compile-out (`CYSIGYR_ENABLED=0`, `CYSIGYR_WITH_EDITOR_META`, `CYSIGYR_WITH_SCRIPT_BINDINGS`, `CYSIGYR_WITH_SERIALIZATION_META`).
- Stable XXH64 `TypeId` (zero `typeid(T).name()`), 32-byte SBO zero-alloc `Variant`, `AnyView`/`AnyMutView`.
- Thread-safe `TypeRegistry` with `ModuleRegistrationScope` (Hot-Reload DLL safe).
- `TypeMeta`, `FieldMeta`, `MethodMeta` (fast thunks + default parameters), `SignalMeta`, `EnumMeta`, `TypeBuilder`.
- Deterministic `.cysigyr.json` `SchemaExporter` with schema diffing.
- Stable pure-C ABI (`CySigyr::CAbi`, `cysigyr_c.h`).
- Language-agnostic multi-runtime scripting contract (`CySigyr::ScriptContract`: `IScriptRuntime`, `ScriptHost`, `ScriptLimits`, `IScriptDebugHook`).

## Known limitations

- Language engines and generated language bindings are external plugins/tools.
- Reflected virtual inheritance is unsupported. Runtime consumers must use consistent metadata ABI flags.
- Linux, macOS and Android presets require validation on their respective targets.
- No separately maintained list of open bug tickets is included here. Consult the [issue tracker](https://github.com/MrMybal/CySigyr/issues) and [manual](Documentation/Documentation.html#/en/troubleshooting#limitations).
