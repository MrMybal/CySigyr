# CySigyr Architecture

CySigyr separates reflection metadata, dynamic invocation, schema export, C FFI, and multi-runtime scripting orchestration into clean layered CMake targets so consumers link only what they need.

## Layer Diagram

```text
User C++20 Code (CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM)
   │
   ├─► CySigyr::Headers (INTERFACE) ───────► CySokl::CySokl
   │     Macros.h, Config.h, Types.h, Attributes.h, AnyView.h, Version.h
   │     (Sufficient alone when CYSIGYR_ENABLED=0: zero runtime linked)
   │
   ├─► CySigyr::Core ──────────────────────► CySigyr::Headers
   │     Variant (32B SBO), TypeRegistry (thread-safe, ModuleId Hot-Reload),
   │     TypeMeta, FieldMeta, MethodMeta, SignalMeta, EnumMeta, SchemaExporter
   │
   ├─► CySigyr::ScriptContract ────────────► CySigyr::Core
   │     IScriptRuntime, ScriptHost (multi-runtime), ScriptLimits, IScriptDebugHook
   │
   └─► CySigyr::CAbi ──────────────────────► CySigyr::Core
         cysigyr_c.h (pure C99/C11 ABI for C#, Rust, Zig, Python, WASM)
```

## Core Design Invariants

1. **No `typeid(T).name()` anywhere**: `TypeId` is always `cysokl::xxh64(canonicalName)` (with `0` remapped to `1`). Missing canonical names fail at compile time with a clear `static_assert`.
2. **32-byte SBO `Variant`**: `sizeof(Variant) == 32`, `alignof(Variant) == 8`. Primitives, `Name`, `Uuid`, `EntityHandle`, `Vec2f/3f/4f`, `Quatf`, `DVec3` (24B), `string_view`, short owned strings (`<= 23` bytes), `EnumValue`, `TypedPtr`/`ConstTypedPtr`, and custom trivially copyable PODs `<= 16` bytes never touch the heap.
3. **Hot-Reload Safe `TypeRegistry`**:
   - Concurrent reads, exclusive writes. The lock is in 16 parts (`std::shared_mutex`, each on cache lines of its own): a reader takes one, always the same for a given thread, a writer takes them all. A lookup result is counted by the part it was read through, not by a counter every thread shares, so dispatch from several threads costs what it costs from one (up to one thread per part). No thread keeps metadata of its own: once a module is unregistered and the results are dropped, nothing refers to it.
   - `unregisterModule(moduleId)` removes all `TypeMeta` and `EnumMeta` owned by `moduleId` from the lookup tables, moves them to a temporary stack list, notifies all `IModuleLifecycleListener`s (e.g. `ScriptHost::onModuleUnregistered`) outside the registry lock while those pointers are still readable for cache matching, then releases them. Metadata is held by `std::shared_ptr<const TypeMeta>`: a lookup result (`declaringType`) or an in-flight `getField` / `invoke` keeps it alive until it completes. `unregisterType` / `unregisterEnum` notify `onTypeUnregistered`; the owner-checked overloads only remove an entry owned by the given module (used by static registrars on DLL unload).
   - Inheritance-aware lookups (`findFieldRecursive`, `getField`, `invoke`, `findSignalRecursive`, `computeBaseOffset`, `castToBase`) go through a flattened per-type index cached in the registry: own and inherited members with their base offsets, keyed by name hash and by id, plus the ancestor list. It is built once, on the first lookup of a type, shared by the parts of the lock, and dropped on every type registration / unregistration, so a base registered after its derived type, or a base reloaded with a DLL, is picked up automatically. Resolution order matches C++ name hiding: own members first, then each base depth-first in declaration order.
   - In shared builds (`CYSIGYR_BUILD_SHARED=ON`), `TypeRegistry::global()` is exported from `cysigyr_core.dll` / `libcysigyr_core.so` so the executable and every plugin DLL share one process-wide registry.
   - The global registry belongs to the host: `TypeRegistry::installGlobal` installs it, its destructor uninstalls it, `global()` panics when none is installed (`GlobalRegistryScope` is the convenience for programs without a host). The library allocates nothing before `main` and keeps nothing after the registry is destroyed.
   - Static declarations: each `CYSIGYR_REFLECT` / `CYSIGYR_REFLECT_ENUM` object is a link of an intrusive list (`detail::StaticDeclaration`, constant-initialized head, spin lock held for pointer updates only). `registerStaticDeclarations()` copies the pending ones, sorts them by canonical name then module id and registers them outside the list lock; each declaration remembers the registry that holds it (`registeredIn`) or refused it (`refusedBy`). Removals (`unregisterModule`, `unregisterType`, `clear`) and registry destruction reset the declarations that made the removed types, so they can be registered again; `unregisterModule` and `unregisterType` end, after the listeners and outside the lock, by registering the declarations that were refused because of the removed types (the newer version of a module, another module with the same container type). A declaration constructed while a global registry is installed registers there immediately; its destructor removes its type (owner-checked) from the registry holding it.
5. **Field offsets and views**: `TypeBuilder` records the byte offset of every field not reached through a virtual base, on its default-constructed prototype, whatever the type's layout. `FieldMeta::view` and `TypeRegistry::fieldView` (dotted paths such as `place.x`) give typed zero-copy views; a field behind a virtual base keeps the getter / setter path only. `cysokl::Vector<T>` fields expose element access through `FieldMeta::sequence`.
6. **Zero embedded script engines**: `CySigyr::ScriptContract` defines only interfaces and the multi-runtime `ScriptHost`. External plugins register themselves at startup.
