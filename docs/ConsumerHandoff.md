# Consumer Handoff — CyngineCore, CyngineEditor, CyngineBuild & External Scripting Plugins

Contract offered by **CySigyr 0.3.0** to all downstream Cyngine layers and future external scripting plugins. Everything described here is implemented, validated (see [Validation.md](Validation.md)), and installed by `cmake --install <build> --prefix <prefix>`.

---

## 1. Consuming CySigyr via CMake

### Installed package (recommended)

```cmake
find_package(CySigyr 0.3 CONFIG REQUIRED) # SameMajorVersion compatibility

# Full reflection + multi-runtime ScriptContract + C ABI:
target_link_libraries(MyModule PUBLIC CySigyr::CySigyr)

# Or link granularly:
target_link_libraries(MyPureCppGame PRIVATE CySigyr::Headers)       # CYSIGYR_ENABLED=0 (0 runtime binary!)
target_link_libraries(MyCore PRIVATE CySigyr::Core)                 # TypeRegistry + Variant + SchemaExporter
target_link_libraries(MyScriptPlugin PRIVATE CySigyr::ScriptContract) # IScriptRuntime + ScriptHost
target_link_libraries(MyFfiBridge PRIVATE CySigyr::CAbi)            # pure C99/C11 cysigyr_c.h (+ cysigyr_script_c.h)
```

Build & install:

```bash
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH=../CySokl/build/install
cmake --build build/release --parallel
cmake --install build/release --prefix build/install
```

Installed layout:

```text
<prefix>/include/cysigyr/...                           public headers (C++20 + pure C11 cysigyr_c.h)
<prefix>/lib/cysigyr_core.lib | libcysigyr_core.a      (+ cysigyr_script, cysigyr_cabi; *d suffix in Debug)
<prefix>/bin/cysigyr_core.dll | cysigyr_script.dll | cysigyr_cabi.dll   (shared build only)
<prefix>/lib/cmake/CySigyr/CySigyrConfig.cmake         + CySigyrConfigVersion.cmake, CySigyrTargets*.cmake
<prefix>/share/doc/CySigyr/LICENSE, README.md, README.fr.md, VERSION.md, VERSION.fr.md, docs/..., Documentation/...
```

`CySigyr::Headers` propagates `cxx_std_20` and `CySokl::CySokl` (re-found via `find_dependency(CySokl CONFIG)`). Shared builds (`CYSIGYR_BUILD_SHARED=ON`) propagate `CYSIGYR_SHARED=1`. When any feature flag is turned OFF at CMake configure time (`CYSIGYR_ENABLED=OFF`, `CYSIGYR_WITH_EDITOR_META=OFF`, `CYSIGYR_WITH_SCRIPT_BINDINGS=OFF`, `CYSIGYR_WITH_SERIALIZATION_META=OFF`), `CySigyr::Headers` propagates the corresponding `=0` definition so every consumer agrees on the exact stripped ABI.

---

## 2. One `TypeRegistry` per Process (Static vs Shared DLL Builds)

`CySigyr::TypeRegistry::global()` is the process-wide registry, but the library never creates it: the host
makes a `TypeRegistry` when it starts, installs it, registers the static declarations and destroys it when it
stops. Nothing is allocated before `main` and nothing is left afterwards.

```cpp
int main() {
    cysigyr::TypeRegistry registry;                  // or: cysigyr::GlobalRegistryScope scope;
    cysigyr::TypeRegistry::installGlobal(&registry); // global() panics while none is installed
    registry.registerStaticDeclarations();           // every CYSIGYR_REFLECT, sorted by name then module id
    // ... run ...
}                                                    // ~TypeRegistry uninstalls itself and frees everything
```

- `CYSIGYR_REFLECT` / `CYSIGYR_REFLECT_ENUM` only link a static declaration into a list (no allocation, no
  registry) until `registerStaticDeclarations()`. The order is by canonical name then module id, so the link
  order never matters and a duplicate name always keeps the lower module id (the other is reported by
  `staticRegistrationFailures()`).
- A plugin loaded while a global registry is installed registers its declarations at once, and removes them
  when it unloads (its static objects are destroyed).
- `unregisterModule`, `unregisterType` and `clear` make the declarations registrable again: a recreated
  registry, or a module removed then re-added, gets its types back with another `registerStaticDeclarations()`.
- C hosts: `cysigyr_registry_create`, `cysigyr_install_global_registry`,
  `cysigyr_registry_register_static_declarations`, `cysigyr_registry_destroy`; call
  `cysigyr_release_thread_buffers()` on each thread that used the C ABI before stopping.

Static or shared library:

| Setup | Build Option | When to use |
| --- | --- | --- |
| **Static** (default) | `-DCYSIGYR_BUILD_SHARED=OFF` | Monolithic executables, standalone tools, or when only one module links `CySigyr::Core`. |
| **Shared** | `-DCYSIGYR_BUILD_SHARED=ON` | Modular **CyngineCore** + hot-reloadable gameplay/editor/scripting DLLs that all share one `TypeRegistry::global()`. |

Shared build rules:
- Every module in a process must use the same `CySigyr` shared libraries (`cysigyr_core.dll`, `cysigyr_script.dll`, `cysigyr_cabi.dll`); never mix static and shared copies.
- Verified by `cysigyr_shared_registry_across_dlls`: a separate plugin DLL registers a type in `TypeRegistry::global()`, the host executable inspects/instantiates/invokes it, and the plugin unregisters cleanly via `ModuleId`.

---

## 3. Contract for **CyngineCore**

### Module & Hot-Reload Lifecycle

1. Tag every reloadable module/DLL with a deterministic `ModuleId`:
   - Either define `-DCYSIGYR_CURRENT_MODULE_NAME="MyPlugin"` on the plugin target (every `CYSIGYR_REFLECT(...)` in that TU automatically uses that `ModuleId`; see `docs/BuildManifest.md`),
   - Or use `cysigyr::ModuleRegistrationScope scope(TypeRegistry::global(), ModuleId::fromName("MyPlugin"))`.
2. Before unloading a plugin DLL:
   - Static declarations of the plugin leave the registry by themselves when the DLL unloads; types added with a `ModuleRegistrationScope` leave when it is destroyed, or call `TypeRegistry::global().unregisterModule(moduleId)`.
   - `TypeRegistry::unregisterModule` atomically removes all `TypeMeta` and `EnumMeta` owned by `moduleId`, notifies all `IModuleLifecycleListener`s (including `ScriptHost::onModuleUnregistered(moduleId)`) while metadata pointers are still readable for cache invalidation, and then destroys the removed metadata cleanly (0 dangling pointers, verified under ASan/UBSan).
   - Call `signal.disconnectModule(moduleId)` on long-lived host objects if plugin listeners subscribed to host signals.
3. Host-owned `ScriptHost`:
   - Initialize once against `TypeRegistry::global()` (`host.initialize(TypeRegistry::global())`).
   - Call `host.tick(dt)` in the simulation loop and `host.shutdown()` before unloading scripting plugin DLLs.

### Zero-Allocation Hot Paths & ABI Sizes

Pinned ABI contracts (`tests/Contracts.cpp`):
- `sizeof(Variant) == 32`, `alignof(Variant) == 8` — 0 heap allocations for `void`, `bool`, `i8..i64`, `u8..u64`, `f32`, `f64`, `cysokl::Name`, `cysokl::Uuid`, `EntityHandle`, `Vec2f`, `Vec3f`, `Vec4f`, `Quatf`, `DVec3` (24B), `std::string_view`, short owned strings (`<= 23` chars), `EnumValue`, `TypedPtr`/`ConstTypedPtr`, and custom trivially copyable PODs `<= 16B`.
- `sizeof(AnyView) == 16`, `sizeof(AnyMutView) == 16` (trivially copyable, zero copy).
- `sizeof(TypeId) == 8` (always XXH64 of explicit canonical name, never `typeid(T).name()`).
- `sizeof(ModuleId) == 8`, `sizeof(FieldId) == 4`, `sizeof(MethodId) == 8`, `sizeof(SignalId) == 8`.
- Field access without copy: every field not reached through a virtual base has a byte offset (`FieldMeta::offset`, standard-layout or not). `FieldMeta::view` / `TypeRegistry::fieldView(instance, "place.x")` return typed views (0 allocations, whatever the field size); `getFieldPath` / `setFieldPath` read and write through dotted paths.
- `cysokl::String` fields are text in `Variant` (like `std::string`); `cysokl::Vector<T>` fields are named `cysokl.Vector<T>` and expose `FieldMeta::sequence` (`SequenceOps`: count, typed element views, resize).
- 0.2: `cysokl::HashMap<K, V>` fields are named `cysokl.HashMap<K,V>` and expose `FieldMeta::map` (`MapOps`: count, lookup from a `Variant` key without allocation for string keys, insert / assign, erase, clear, allocation-free `forEach`). Every `cysokl::Vector` / `cysokl::HashMap` used by a reflected field, parameter or return type is also registered as a synthetic `TypeMeta` (`TypeFlags::Sequence` / `TypeFlags::Map`, `sequence` / `map` / `boxing` ops, schema entry): the first module that declares it owns it, the others take over when it unloads.
- 0.2: `VariantKind::Callable` (`ScriptCallable`, a reference-counted handle): copying it is an atomic increment, no allocation. `const T&` parameters of boxed types bind directly to the argument's box or pointer view (no copy).
- 0.3: a `T&` parameter is the caller's object, given by `Variant::fromPtr` (exact type), or the call is refused (`InvalidArgument`); also for `ScriptFunction<R(T&)>` and `Signal<T&>`.
- Measured hot-path latencies: `FieldMeta::get/set` 4.9–12.3 ns/op, `MethodMeta::invoke` 35.5 ns/op, `Signal::emit` 19–20 ns/op — all verified **0 heap allocations**.

---

## 4. Contract for **CyngineEditor**

- **Property Inspector**:
  - Iterate `TypeMeta::fields` (and walk `TypeMeta::bases` via `TypeRegistry::castToBase` to render inherited sections).
  - Read `FieldFlags` (`EditAnywhere`, `VisibleAnywhere`, `ReadOnly`, `Hidden`, `Deprecated`), `FieldMeta::defaultValue`, `FieldMeta::editor` (`category`, `tooltip`, `displayName`, `minValue`, `maxValue`, `step`, `hasRange`), and `FieldMeta::attributes` (`AttributeSet`).
  - For enum fields, look up `TypeRegistry::findEnum(field.typeId)` to populate dropdowns or bitflag checkboxes (`EnumMeta::isBitFlags`, `formatValue`, `fromString`).
- **Schema Export & Codegen Trigger**:
  - Call `SchemaExporter::exportJson(TypeRegistry::global())` to write `.cysigyr.json` for external IDE/tooling generators (`.d.luau`, `.cs`, Nodal node palettes).
  - Compare `SchemaExporter::computeSchemaHash(reg)` to skip regeneration when nothing changed, and use `SchemaExporter::captureSnapshot` + `SchemaExporter::diff` to surface breaking schema changes on Hot-Reload.
- **Unified Script Debugger**:
  - Implement `cysigyr::IScriptDebugHook` once in `CyngineEditor` and attach it via `ScriptHost::setDebugHook(&editorHook)`.
  - Works uniformly for both text languages (`ScriptBreakpoint::line`) and visual graphs (`ScriptBreakpoint::nodeId`).
  - 0.2, DAP model: return `true` from `supportsAsyncStops()`; runtimes with `ScriptRuntimeCapabilities::AsyncDebugging` then park the stopped thread and call `onStopped` instead of blocking in `onBreakpoint`. Serve the debugger from its own thread through the runtime (`debugThreads`, `stackTrace`, `scopes`, `variables`, `evaluate`, `debugResume`, `debugPause`) and `ScriptHost::setSourceBreakpoints` / `setExceptionBreakMode`. See [ScriptRuntimeContract.md](ScriptRuntimeContract.md#asynchronous-debugging-dap-model).
  - Diagnostics carry a range (`endLine`, `endColumn`) and a stable `code` for squiggles and suppression.
- **Script-facing names**: `FieldMeta`, `MethodMeta`, `SignalMeta`, `TypeMeta` and `EnumMeta` carry `scriptAttributes` (`script.name`, `script.library`, `script.hidden`, `deprecated`, `deprecated.since`, `deprecated.replacement`), exported as `"scriptAttributes"` in the schema; `TypeFlags::Namespace` marks static-only function groups.

---

## 5. Contract for **CyngineBuild** (Profiles & Stripping)

Map Cyngine build configurations directly to CySigyr CMake flags:

| CyngineBuild Profile | CMake Flags | Result |
| --- | --- | --- |
| **Debug / Development / Editor** | *(defaults: all `ON`)* | Full reflection, editor tooltips/ranges, methods/signals, `ScriptContract`, `CAbi`. |
| **Shipping (Scripted Game)** | `-DCYSIGYR_WITH_EDITOR_META=OFF` | Zero editor tooltip/category strings in binary; scripting, signals, serialization intact. |
| **Shipping (100% C++ + Save/Replication)** | `-DCYSIGYR_WITH_EDITOR_META=OFF -DCYSIGYR_WITH_SCRIPT_BINDINGS=OFF` | Zero editor strings, zero method/signal thunks instantiated, `ScriptContract` omitted; field/enum reflection & `FieldId` intact. |
| **Shipping (100% C++, Zero Reflection)** | `-DCYSIGYR_ENABLED=OFF` (link `CySigyr::Headers` or `CySigyr::CySigyr`) | All `CYSIGYR_REFLECT*` macros compile completely away; 0 bytes metadata, 0 runtime library linked. |

Optional integrations remain `OFF` by default until explicitly enabled by `CyngineBuild`:
- `-DCYSIGYR_WITH_CYSKALYR=OFF`
- `-DCYSIGYR_WITH_CYKIVE=OFF`

---

## 6. Contract for Future External Scripting Plugins (Luau / C# / AngelScript / WASM / Nodal)

1. **C++ plugins (Luau, AngelScript, Nodal, embedded WASM)**:
   - Depend on `find_package(CySigyr CONFIG REQUIRED)` and link `CySigyr::ScriptContract`.
   - Implement `cysigyr::IScriptRuntime` and register on the host's `ScriptHost`.
   - Use `TypeRegistry` (`findType`, `getField`, `setField`, `invoke`, `invokeStatic`, `connectSignal`, `emitSignal`) to bridge script calls to C++ without writing per-class boilerplate.
   - Enforce `ScriptExecutionLimits` (`maxInstructions`, `maxMemoryBytes`, `maxCallDepth`, `maxExecutionTimeUs`, `allowFileIo/Network/NativeFfi`) and report violations via `IScriptDebugHook::onLimitExceeded`.
   - 0.2: enforce them **per execution context** (`ScriptLoadRequest::context`, `setContextLimits` / `clearContextLimits`) and declare `ScriptRuntimeCapabilities::ExecutionContexts`; without it, `ScriptHost` refuses every context but the default one (`NotSupported`).
   - 0.2: hand script closures to C++ as `ScriptCallable`s (`ScriptCallable::create(ops, target)`), keep them per module and `invalidate()` them when the module unloads or hot-reloads and on shutdown. A callable runs under the limits of its creator's context, whoever calls it. C++ APIs take and return `ScriptFunction<R(Args...)>`.
   - Implement `onModuleUnregistered(ModuleId)` to drop cached `TypeMeta*` pointers and disconnect module-owned script callbacks. `ScriptHost` also forwards individual type removals as module invalidation. Only registry listeners (`IModuleLifecycleListener`) expose the finer `onTypeUnregistered(TypeId, ModuleId)` callback.
   - `TypeRegistry::generation()` changes on every registration change (values are unique process-wide): compare it to know whether cached bindings or an exported schema are still current.
   - Prefer `findTypeShared` or the `declaringType` member of lookup results when a cached pointer may outlive a concurrent `unregisterModule`. Hot paths can dispatch by id: `getField/setField(FieldId)`, `invoke/invokeConst(MethodId)`.
2. **Non-C++ / Managed FFI plugins (C# / .NET, Rust, Zig, Python, WASM host)**:
   - Link `CySigyr::CAbi` (`cysigyr_cabi.dll` / `libcysigyr_cabi.so`) and bind `include/cysigyr/c_api/cysigyr_c.h` (pure C99/C11).
   - 0.2: callables cross the ABI (`cysigyr_callable_*`; a callable in a variant the library writes is owned by the caller, one it reads is borrowed). `include/cysigyr/c_api/cysigyr_script_c.h` drives a `ScriptHost` from C (contexts and limits, load, hot reload, unload, `invoke_export`, `tick`); the engine registers the C++ runtimes and hands the host over with `cysigyr_script_host_from_cpp`.
   - Consume `.cysigyr.json` (via `cysigyr_export_schema_json` or `SchemaExporter::exportJson`) to auto-generate typed bindings (`.d.luau`, `.cs`, Rust traits, Nodal palettes).

---

## 7. Thread-Safety Summary

| Thread-safe | Requires external synchronization |
| --- | --- |
| `TypeRegistry` lookups, `registerType/Enum`, `unregisterModule` (readers do not slow each other down, a registration waits for all of them; metadata held by `shared_ptr`, dispatch keeps it alive for the call) | Mutating the same reflected C++ object instance concurrently via `setField` / `invoke` |
| `ScriptHost` runtime registration, settings, script routing, `onModuleUnregistered` (runtimes are called **outside** the locks of the slots and settings, so a script may call back into the host while other threads configure it) | `Signal<Args...>` `connect` / `disconnect` concurrent with `emit` on the same signal instance from **another thread** (re-entrant connect/disconnect from a callback on the emitting thread is safe) |
| `SchemaExporter::exportJson` / `captureSnapshot` (works on shared snapshots of the registry) | Raw `const TypeMeta*` from `findType()` used while another thread unregisters its module |
| `ScriptCallable` copies, calls and `invalidate()` from any thread (atomic reference count and validity flag; a call already past the validity check may still run) | A runtime's `ScriptCallableOps::call` racing with its own teardown (the runtime checks its liveness under its own lock) |
| `ScriptDebugGate` (`park`, `resume`, `runOnStoppedThread`, `requestPause`, `close`) | |
| C ABI signal callbacks: string arguments point into the emitted values (valid during the callback) | `cysigyr_get_field` / `cysigyr_invoke_*` string results (per-thread buffer, valid until the next such call on the same thread) |
