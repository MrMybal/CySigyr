# CySigyr Version History

Current library version: **0.3.0**, **in development** (everything since 0.1.0 is listed under Unreleased). [Français](VERSION.fr.md).

## Unreleased

Library audit (2026-12-22), 0.3.0, **ABI epoch 3**: rebuild every module and plugin against these headers (an object
compiled against 0.2 does not link: `CYSIGYR_ABI_EPOCH`). The schema hash of an existing registry does not change;
only the `cysigyrVersion` line of an exported `.cysigyr.json` does. Some calls that quietly did the wrong thing now
fail:

- **B1 — a `T&` parameter is the caller's own object** (method, `ScriptFunction<R(T&)>`, `Signal<T&>`), given by a
  pointer to exactly that type (`Variant::fromPtr`, `CYSIGYR_VARIANT_PTR`). It was a copy: the call succeeded and what
  the function wrote was lost. Any other argument (a value, a number, a read-only pointer) is now `InvalidArgument` and
  the function does not run. A raw or script listener of a `Signal<T&>` receives a typed pointer instead of a value. A
  typed listener of any signal no longer makes its own copy of a large `const T&`.
- **B4 — a finite number out of the f32 range** given to an `f32` parameter or field is `OutOfRange`; it became an
  infinity. NaN and infinities still pass.
- **B6 — an integer out of an enum's range** is `OutOfRange` (300 for an enum on `u8` gave 44). `Variant::tryGet<E>`
  answers nothing in that case. A `u64` enum accepts the numbers above the largest `i64`.
- **B7 — a dynamic emission with arguments that do not convert** (`TypeRegistry::emitSignal`, `SignalMeta::emit`,
  `cysigyr_emit_signal`) returns the conversion's error and calls no listener; it succeeded and skipped the typed
  listeners. About 5 ns more per emission; `Signal::emit` from C++ does not change.
- **A2 — a description with twins is refused**: two fields of one name or one id, two methods (overloads included), two
  signals or two enum values of one name. `registerType` / `registerEnum` return `InvalidArgument` and name the type and
  the member. Before, the second one could never be reached.
- **A1 — a `ScriptFunction` that returns a `std::string_view`** does not compile (`static_assert`): the view pointed
  into a destroyed value. Return a `std::string`. Nor does a `T&` parameter that a typed pointer cannot designate
  (a `ScriptFunction`, `long`...).
- **B9 — C ABI.** A struct or a container has no C kind: as a result, it is `CYSIGYR_ERR_NOT_SUPPORTED` (it was `VOID`
  with `CYSIGYR_OK`); as an argument of a signal callback or a C callable, a `CYSIGYR_VARIANT_CONST_PTR` to the object
  (it was `VOID`).
- **B9 — `ScriptDebugGate::close` from a thread the gate holds** panics and says what to call instead; it hung for ever.

Fixed without a new refusal:

- **B5 — a whole floating-point number for an unsigned integer** (`3.0` for a `u32`) is accepted, as it already was for
  a signed one. Script languages whose only number is a double need it.
- **B2 — `ScriptHost` never calls a runtime under its settings lock**: a runtime or a script that called the host back
  from `setLimits`, `setDebugHook`, `setSourceBreakpoints`... could deadlock with another thread. Settings changed
  while a runtime registers reach it. A debug hook must outlive the calls in progress when it is replaced
  (`docs/ScriptRuntimeContract.md`).
- **B3 — a refused static declaration takes over** when the type that held its name leaves the registry: a module
  reloaded under a new DLL before the old one is unloaded keeps its types. Its entry then leaves
  `staticRegistrationFailures()`, which used to keep it.
- **B8 — `TypeRegistry::fieldIdCollisions()`** (new) lists the fields that an id does not reach through a derived type,
  because the type, or another base, uses the same id. Also logged by `registerStaticDeclarations()` when tracing is on.
- **B9 — `EnumMeta::fromString`** (and `cysigyr_enum_from_string`) reads back the flags `formatValue` writes, bits without
  a name included (`"A | 8"`), and an enumerator's number (`"1"`). An enum without flags still refuses a number that
  no enumerator has.
- **O1 — registry reads from several threads no longer slow each other down**: on 8 threads, `getField` by name goes
  from 562 to 36 ns and `invokeConst` from 261 to 39 ns; one thread alone pays about 1 ns more (`docs/Validation.md`).
  A registration waits for all the readers.

- Tests: `cysigyr_audit_20261222_regression`, `cysigyr_debug_gate_closed_from_parked` / `_from_task`,
  `cysigyr_refuses_view_return` / `_off`, `cysigyr_refuses_callable_reference`, and two cases in
  `cysigyr_schema_and_cabi_regression`. Two older tests said the opposite of B3 and follow the new rule
  (`AuditRegression`, `StaticDeclarationRegression`).
- Validated against CySokl `065c09afa37f254c3397ad8aa190e997698d2719` (0.5.0), CySkalyr
  `b4b8621e21ef0fc85f94156796307039491a6b0b` (0.12.1), CyKive `1074dc82826ed7f6413ac6ac898c9833afca3534` (0.6.0).

Cyngine second handoff (2026-12-16), 0.2.2: an addition, no ABI change (ABI epoch 2, same schema hashes for existing
registries). Reported by Cyngine (fiche of 2026-12-13), found with CyBryd.

- **Methods that can refuse.** A bound method may return `cysokl::Status` or `cysokl::Result<T>` (including
  `Result<void>`); before, such a method could not be bound at all. `invoke` gives the caller a void `Variant` or the
  `T`, and a failed status is the failure of the call, which a script language raises as an error of the script: a
  host function can now refuse what a script asks. `MethodMeta::returnTypeId`, `returnCallable` and the container
  declaration name what the caller receives (`void` for `Status`, `T` for `Result<T>`). `detail::MethodReturnTraits`
  in `reflect/TypeBuilder.h`. Test: `cysigyr_method_result` (`tests/MethodResultRegression.cpp`, 3 cases).
- **Trace default.** When `CYSIGYR_TRACE_ENABLED` is not defined (sources compiled by a host's own build), the sources
  follow `CYINSIGHTLIB_ENABLED`, like CySokl, CySkalyr and CyKive (`src/core/Trace.h`). The CMake build still defines
  it from `CYSIGYR_TRACE`. Test: `cysigyr_trace_follows_cyinsight` (and `_on` with tracing), compile-time checks.
- Validated against CySokl `19bd887ec65737ec11f04e8d43023dd9dc9494b7` (0.4.0), CySkalyr
  `87ec6dd4d0ba06aa3166f7659ae8d1923395a54b` (0.12.1), CyKive `e0543b77a3b23e460168c22264fe17bc267e7062` (0.5.0),
  CyInsightLib `bc844721f2c1be0d037cc506be4f7d0d921329a4` (0.1.1).

Dependency update (2026-12-04), 0.2.1: no interface, ABI or behaviour change (ABI epoch 2, same schema hashes).

- Validated against CySkalyr 0.12.0 (`a1414a456c77c6c38cd94f8012d2d67cb36ef8bf`) from its official prefixes. CySkalyr
  0.12.0 changes no result of 0.11 and only adds header types; `CYSIGYR_WITH_CYSKALYR` still asks for any
  `CySkalyr` package (no pinned version). CySigyr's sources are unchanged.
- Also validated against CySokl `a2a6c2db879d62883dbf362215f814ddb6dfc73e` (0.3.1), CyKive
  `66360a64f3577ac2f4da02e3fe56f77870a0cf01` (0.5.0), CyInsightLib `bc844721f2c1be0d037cc506be4f7d0d921329a4`
  (0.1.1).
- The manual's overview and `cydoc.config.json` give the current version (they still said 0.1.0).

CyBryd script contract additions (2026-12-04), ABI epoch 2. Nothing below changes behaviour for code that does not use
it, but binary compatibility with 0.1 is broken: **rebuild every plugin and module against the 0.2 headers.**

Breaking or source-affecting changes:

- **Breaking (binary) — ABI epoch 2.** New virtuals appended to `IScriptRuntime` and `IScriptDebugHook`, new members in
  `TypeMeta`, `FieldMeta`, `EnumMeta`, `MethodMeta`, `SignalMeta`, `ParamMeta`, `ScriptLoadRequest`,
  `ScriptBreakpoint`, `ScriptStackFrame`, `ScriptDiagnostic`. `CYSIGYR_ABI_EPOCH` joins the link-time guard: an object
  compiled against 0.1 headers fails to link with a 0.2 Core (`LNK2038 'CYSIGYR_ABI_EPOCH'` with MSVC / clang-cl, the
  guard symbol is now `cysigyr_abi_cfg_A2_E<e>_S<s>_Z<z>`).
- **Source — `VariantKind::Callable`** is appended to `VariantKind` (existing values unchanged). An exhaustive `switch`
  over `VariantKind` without `default` warns (`-Wswitch`, an error under `-Werror`).
- **Source — aggregate initialization.** Positional or partially designated initialization of `ScriptLoadRequest`,
  `ScriptBreakpoint`, `ScriptStackFrame` or `ScriptDiagnostic` now triggers `-Wmissing-field-initializers` /
  `-Wmissing-designated-field-initializers` (errors under `-Werror`). Default-construct and assign the fields instead.
- **C ABI — status code.** An `InvalidState` status is reported as the new `CYSIGYR_ERR_INVALID_STATE` (9) instead of
  `CYSIGYR_ERR_INTERNAL`.
- **C ABI — ownership.** A callable in a variant the library writes (`cysigyr_get_field`, `cysigyr_invoke_*`,
  `cysigyr_callable_call`, `cysigyr_script_host_invoke_export`) is a reference owned by the caller: release it with
  `cysigyr_callable_release` or `cysigyr_variant_release`. Variants of the 0.1 kinds own nothing.
- **Registry and schema contents.** Every `cysokl::Vector<T>` / `cysokl::HashMap<K, V>` used by a reflected field,
  parameter or return type now also appears as a synthetic type (`cysokl.Vector<T>`, `cysokl.HashMap<K,V>`) in the
  registry, in `typeCount()` and in exported schemas (the schema hash of such a registry changes once).

Additions:

- Added: **execution contexts** — `ScriptContextId`, `ScriptLoadRequest::context`, `ScriptHost::setContextLimits` /
  `clearContextLimits` / `contextLimits` / `hasContextLimits`, `IScriptRuntime::setContextLimits` /
  `clearContextLimits`, capability `ExecutionContexts`. A context other than the default one on a runtime without
  the capability is refused with `NotSupported`.
- Added: **callables** — `ScriptCallable` (reference-counted handle, invalidation, `InvalidState` after the target dies),
  `VariantKind::Callable` (`sizeof(Variant)` stays 32, copies allocate nothing), `ScriptFunction<R(Args...)>`
  (typed calls returning `cysokl::Result<R>`, `std::function` fallback when `CYSIGYR_ENABLED=0`), `makeScriptCallable`,
  `ParamMeta::callable`, `MethodMeta::returnCallable`, schema keys `"callable"` / `"returnCallable"`.
- Added: **diagnostics** — `ScriptDiagnostic::endLine`, `endColumn`, `code`.
- Added: **asynchronous debugging (DAP model)** — capability bits `AsyncDebugging`, `Pause`, `ConditionalBreakpoints`,
  `HitCounts`, `LogPoints`, `ExceptionBreakpoints`, `Evaluate`, `Variables`, `Columns`; `IScriptRuntime::debugResume`,
  `debugPause`, `debugThreads`, `stackTrace`, `scopes`, `variables`, `evaluate`, `setSourceBreakpoints`,
  `setExceptionBreakMode` (default `NotSupported`); `IScriptDebugHook::supportsAsyncStops`, `onStopped`,
  `onContinued`; `ScriptStopEvent`, `ScriptDebugThread`, `ScriptDebugScope`, `ScriptDebugVariable`,
  `ScriptBreakpointStatus`, `ScriptExceptionBreakMode`; `ScriptBreakpoint::id`, `column`, `condition`,
  `hitCondition`, `logMessage`; `ScriptStackFrame::frameId`, `threadId`, `column`; `ScriptHost::setSourceBreakpoints`,
  `setExceptionBreakMode`; helper `ScriptDebugGate` (park, resume, run on the stopped thread, pause requests, close).
- Added: **script attributes** — `scriptAttribute(key, value)` on every builder, `scriptAttributes`
  (`ScriptAttributeSet`, pointer-sized until used) on type, field, method, signal and enum metadata under
  `CYSIGYR_WITH_SCRIPT_BINDINGS`, keys in `cysigyr::script_attr`, schema key `"scriptAttributes"`;
  `TypeFlags::Namespace`.
- Added: **containers and binding** — `cysokl::HashMap<K, V>` fields (`FieldMeta::map`, `MapOps` with allocation-free
  lookup and visitation), synthetic container `TypeMeta`s (`TypeFlags::Sequence` / `Map`, `TypeMeta::sequence` /
  `map`), `TypeMeta::boxing` / `boxCopy` / `boxMove`, `Variant::tryView<T>()`; `const T&` parameters of boxed types
  bind in place (no copy) and `extract<T>()` copies out of an exact-type pointer view. `SequenceOps` moved to
  `<cysigyr/reflect/ContainerOps.h>` (still included by `FieldMeta.h`).
- Added: **C ABI** — `CYSIGYR_VARIANT_CALLABLE`, `cysigyr_callable_vtable_t`, `cysigyr_callable_create` / `retain` /
  `release` / `invalidate` / `is_valid` / `call`, `cysigyr_variant_release`; new header
  `<cysigyr/c_api/cysigyr_script_c.h>` (script host: lifetime, limits of each context, load, hot reload, unload,
  `invoke_export`, `tick`; C++ hosts hand theirs over with `cysigyr_script_host_from_cpp`).
- Tests: `cysigyr_script_extensions_regression`, `cysigyr_callable_container_regression`; callables and script host in
  `CAbiPureCTest.c` / `SchemaAndCAbiRegression.cpp`; stripping sentinels for `scriptAttribute`; callable measurements
  (Variant copy 2.9 ns, call 2.6 ns, `ScriptFunction` call 5.6 ns, 0 allocations).
- Not added: reflected free functions (expose them as static methods of a `TypeFlags::Namespace` type).

Optional CyInsightLib 0.1.1 tracing (2026-12-04), off by default; an OFF build is unchanged and needs no SDK:

- Added: CMake options `CYSIGYR_TRACE` (OFF) and `CYSIGYR_TRACE_FETCH` (ON), `cmake/CySigyrTrace.cmake` (a parent
  target, else a shared CyInsightLib 0.1.1 package, else `v0.1.1`, commit `bc844721`; a static runtime is refused), definition
  `CYSIGYR_TRACE_ENABLED` exported by `CySigyr::Headers`, package variable `CySigyr_TRACE_ENABLED` and
  `find_dependency(CyInsightLib 0.1.1)` in an instrumented package. Only the `.cpp` files are instrumented (private
  link): instrumented and plain consumers share one ABI.
- Added: scopes `CySigyr/Registry/*`, `CySigyr/Schema/*`, `CySigyr/Script/*`, `CySigyr/Debug/Parked`; one site per
  runtime for its exports and ticks (`CySigyr/Script/<runtime>/InvokeExport`, `/Tick`, created at registration and
  found again when the runtime registers again); values `CySigyr/Registry/Types`, `CySigyr/Script/Runtimes`; static
  registration failures logged as warnings. The application owns the session; CySigyr never creates one.
- Added: example `CyInsightCapture` (checks its own capture when built with tracing), test `cysigyr_trace_disabled`
  (no SDK, no argument evaluated), `build.py --trace`, `--cyinsight-source`, `--cyinsight-prefix`,
  `--no-trace-fetch`, `validate.py --cyinsight-source`, manual page "Debug with CyInsightLib".
- Validated against CySokl `b9a4545725c749f9423e568a0be0f49d4e69491f` (0.3.1), CySkalyr
  `24ba251218c2eb33ded0c35f72d2fa1ba6d750be` (0.11.1), CyKive `a972acb23ed6dae40ebc2f9749e9ead91a0dffe6` (0.4.1),
  CyInsightLib `bc844721f2c1be0d037cc506be4f7d0d921329a4` (0.1.1).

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
