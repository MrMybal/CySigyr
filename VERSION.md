# CySigyr Version History

Current library version: **0.1.0**, **in development**. The source tree also includes the changes listed under Unreleased. [Français](VERSION.fr.md).

## Unreleased

Fixes and optimizations to reflection, schema export and scripting lifecycle; Cyngine handoff (fiche 4):
validated against the latest commits of CySokl, CySkalyr and CyKive, Clang 23.1.7, four build tiers.

Cyngine handoff (2026-12-04):

- **Breaking — host-owned global registry.** The library no longer creates a registry on first use.
  `TypeRegistry::installGlobal(registry)` installs one (a registry uninstalls itself when destroyed),
  `TypeRegistry::global()` panics when none is installed, `installedGlobal()` returns it or null.
  `GlobalRegistryScope` (make one at the top of `main`) owns, installs and fills one for programs without a host.
- **Breaking — static declarations fill nothing before `main`.** `CYSIGYR_REFLECT` / `CYSIGYR_REFLECT_ENUM` link a
  `detail::StaticDeclaration` into a list without allocating. `registerStaticDeclarations()` applies them sorted by
  canonical name then module id (link-order independent; a duplicate name keeps the lower module id). A declaration
  made while a global registry is installed (module loaded at run time) registers at once and leaves on destruction.
  `unregisterModule`, `unregisterType` and `clear` make the declarations registrable again (a recreated registry or
  a re-added module gets its types back); `clear` also empties `staticRegistrationFailures()`. The registrars expose
  `registeredIn` / `refusedBy` instead of `registered`.
- Added: C ABI `cysigyr_registry_create`, `cysigyr_registry_destroy`, `cysigyr_install_global_registry`,
  `cysigyr_registry_register_static_declarations`, `cysigyr_release_thread_buffers`; `cysigyr_global_registry()`
  returns NULL while no registry is installed.
- Fixed: field offsets are recorded for every field not reached through a virtual base (types with a base holding
  fields, a vtable or a `std::string` member had none).
- Added: zero-copy field views and dotted paths — `FieldMeta::view`, `TypeRegistry::fieldView` (`"place.x"`),
  `getFieldPath`, `setFieldPath`; `FieldMeta::isConstMember`.
- Added: `cysokl::String` fields read and written as text (Variant string kinds, canonical name `cysokl.String`);
  `cysokl::Vector<T>` canonical names (`cysokl.Vector<f32>`) and element access through `FieldMeta::sequence`
  (`SequenceOps`).
- Added: CMake `CYSIGYR_CYNGINE_STRICT`, `CYSIGYR_CYNGINE_TIER`, `CYSIGYR_CURRENT_MODULE_NAME`; `-Wno-c2y-extensions`
  for Clang 23 (`__COUNTER__` under `-Wpedantic`).
- Added: `scripts/deps.py` (latest dependency commits, no pinned version), `scripts/validate_cyngine.py` (four tiers,
  Windows and WSL, unity check), `docs/BuildManifest.md`; `validate.py` turns `CYSIGYR_WITH_CYSKALYR` /
  `CYSIGYR_WITH_CYKIVE` on.
- Tests: `cysigyr_field_offset_regression`, `cysigyr_static_declaration_regression`, `cysigyr_static_order_ab` /
  `_ba`, `cysigyr_module_name_regression`; every test `main` installs a registry.
- Dependencies from the official prefixes of the sibling checkouts (`scripts/prefixes.py`, each checked against its
  checkout's version); `build.py`, `validate.py` and `build_android.py` use them by default (`--deps` /
  `--deps-from-source` rebuild from source). `scripts/install_prefixes.py` publishes CySigyr's own `build/install`,
  `install-shared`, `install-linux`, `install-linux-shared` and `install-android-arm64-v8a`, each tested and checked
  by `tests/consumer`; `validate.py` now installs into `build/validate-install-*`.
- Fixed: the installed package finds CySkalyr / CyKive again when built with them; Linux shared libraries carry a run
  path to what they link; `ScriptHost`'s vtable is exported from the Linux shared object.
- Fixed: GCC builds (`CYSIGYR_DECLARE_TYPE_NAME` / `CYSIGYR_REFLECT` no longer qualify the specialised trait with a
  leading `::`; no set-but-unused warning for methods without parameters) and Android NDK r27 builds (clang 18 crashed
  on `Variant`'s heap-box operations, now plain functions).
- Validated against CySokl `db9846efdb2c98a8ebfc3a66fae120ea63e78bb2` (0.3.0), CySkalyr
  `b4f0ab17dd084d68ef076300d04953c19e4a944f` (0.11.0), CyKive `0af1f46fc33d9d25a5928a54d0065df14bc293a3` (0.4.0).

Audit (2026-12-03):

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
- Reflected virtual inheritance is unsupported (a field reached through a virtual base has no direct offset and keeps the copy path). Runtime consumers must use consistent metadata ABI flags.
- Linux, macOS and Android presets require validation on their respective targets.
- No separately maintained list of open bug tickets is included here. Consult the [issue tracker](https://github.com/MrMybal/CySigyr/issues) and [manual](Documentation/Documentation.html#/en/troubleshooting/limitations).
