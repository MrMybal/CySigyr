# Script Runtime Contract (`CySigyr::ScriptContract`)

CySigyr embeds **zero** scripting languages. Instead, `CySigyr::ScriptContract` provides a uniform C++20 interface so external language plugins (Luau, C#, AngelScript, WASM, Nodal visual scripting) plug into a single `ScriptHost` simultaneously.

## Implementing an External Plugin

1. Link against `CySigyr::ScriptContract` (or `CySigyr::CySigyr`).
2. Implement `cysigyr::IScriptRuntime`:
   - `runtimeName()` (e.g. `"luau"`, `"csharp"`, `"angelscript"`, `"wasm"`, `"nodal"`)
   - `fileExtension()` (e.g. `".luau"`, `".cs"`, `".as"`, `".wasm"`, `".nodal"`)
   - `initialize(TypeRegistry&)` / `shutdown()`
   - `loadScript(...)`, `hotReloadScript(...)`, `unloadScript(...)`
   - `tick(f32 deltaSeconds)`
   - `invokeExport(ScriptModuleHandle, std::string_view exportName, Span<const Variant> args)`
   - `setLimits(const ScriptLimits&)` (instruction, memory, recursion, wall-clock, I/O quotas)
   - `setDebugHook(IScriptDebugHook*)`, `addBreakpoint(...)`, `clearBreakpoints()` (supports both source `line` and visual graph `nodeId` breakpoints)
   - `onModuleUnregistered(ModuleId)` — **mandatory**: invalidate cached `TypeMeta*` pointers and unload/disconnect any script bindings tied to `moduleId`.
   - Individual type removals also invalidate the module through `ScriptHost`; `onTypeUnregistered(TypeId, ModuleId)` belongs to registry listeners (`IModuleLifecycleListener`), not to `IScriptRuntime`.

### Threading and re-entrancy

- `ScriptHost` never holds its locks while calling a runtime: `tick`, `invokeExport`, `loadScript` and the module notifications may call back into the host (`setLimits`, `addBreakpoint`, `runtimeNames`, `aggregatedStats`, …) and into `TypeRegistry` (including `unregisterModule`).
- `setLimits`, `setDebugHook` and breakpoints are forwarded once to every registered runtime (also to runtimes registered later).
- `runtimeNames()` returns owning `std::string`s. Handles from before `shutdown()` stay invalid after a new `initialize()` (generations are preserved).
- A cached `FieldMeta*` / `MethodMeta*` checks the instance type: passing an object of another type returns `InvalidArgument` instead of reinterpreting memory. For inherited members, go through `TypeRegistry` (which adjusts the view to the declaring base).
3. Register the plugin on `ScriptHost`:

```cpp
cysigyr::ScriptHost host;
host.initialize(cysigyr::TypeRegistry::global()); // the registry the host installed (installGlobal / GlobalRegistryScope)
host.registerRuntime(createLuauRuntime());
host.registerRuntime(createNodalRuntime());

auto handle = host.loadScriptAuto({ "scripts/boss.luau", cysokl::toBytes(src) }).value();
host.invokeExport(handle, "onSpawn", args);
```

See [examples/MockScriptRuntimePlugin.cpp](../examples/MockScriptRuntimePlugin.cpp) and [tests/ScriptContractRegression.cpp](../tests/ScriptContractRegression.cpp) for complete working reference implementations.
