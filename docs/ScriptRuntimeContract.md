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
   - `setLimits(const ScriptLimits&)` (instruction, memory, recursion, wall-clock, I/O quotas) and, with `ExecutionContexts`, `setContextLimits` / `clearContextLimits`
   - `setDebugHook(IScriptDebugHook*)`, `addBreakpoint(...)`, `clearBreakpoints()` (supports both source `line` and visual graph `nodeId` breakpoints)
   - `onModuleUnregistered(ModuleId)` — **mandatory**: invalidate cached `TypeMeta*` pointers and unload/disconnect any script bindings tied to `moduleId`.
   - Individual type removals also invalidate the module through `ScriptHost`; `onTypeUnregistered(TypeId, ModuleId)` belongs to registry listeners (`IModuleLifecycleListener`), not to `IScriptRuntime`.

### Threading and re-entrancy

- `ScriptHost` never holds the locks of its slots and settings while calling a runtime: `tick`, `invokeExport`, `loadScript` and the module notifications may call back into the host (`setLimits`, `addBreakpoint`, `runtimeNames`, `aggregatedStats`, …) and into `TypeRegistry` (including `unregisterModule`), while other threads configure the host. A runtime may therefore hold its own lock while it runs a script and take the same lock in `setLimits`, `setContextLimits` or `setDebugHook`.
- Only `initialize`, `shutdown`, `registerRuntime` and `unregisterRuntime` are serialized, by a recursive lock held while a runtime initializes or shuts down: a script must not call them while another thread may be in one of them.
- A runtime receives configuration calls from any thread from its registration on, `initialize` included.
- `setLimits`, `setContextLimits`, `setDebugHook`, `setExceptionBreakMode` and breakpoints are forwarded to every registered runtime (also to runtimes registered later). When several threads change the same setting at once, a runtime may receive an older value again, then the current one: every runtime ends with the value the host keeps. Breakpoints are never given twice and arrive in order; a call made while another thread is delivering to the same runtime leaves its breakpoint to that thread.
- A debug hook must stay alive until the `setDebugHook` call that replaces it has returned, and any other `setDebugHook` or `registerRuntime` running meanwhile in another thread.
- `runtimeNames()` returns owning `std::string`s. Handles from before `shutdown()` stay invalid after a new `initialize()` (generations are preserved).
- A cached `FieldMeta*` / `MethodMeta*` checks the instance type: passing an object of another type returns `InvalidArgument` instead of reinterpreting memory. For inherited members, go through `TypeRegistry` (which adjusts the view to the declaring base).
3. Register the plugin on `ScriptHost`:

```cpp
cysigyr::ScriptHost host;
host.initialize(cysigyr::TypeRegistry::global()); // the registry the host installed (installGlobal / GlobalRegistryScope)
host.registerRuntime(createLuauRuntime());
host.registerRuntime(createNodalRuntime());

cysigyr::ScriptLoadRequest request;
request.virtualPath = "scripts/boss.luau";
request.payload = cysokl::toBytes(src);
auto handle = host.loadScriptAuto(request).value();
host.invokeExport(handle, "onSpawn", args);
```

See [examples/MockScriptRuntimePlugin.cpp](../examples/MockScriptRuntimePlugin.cpp) and [tests/ScriptContractRegression.cpp](../tests/ScriptContractRegression.cpp) for complete working reference implementations.

## 0.2 additions

Every addition below is optional for a runtime: a 0.1 runtime recompiled against 0.2 keeps working, every new
virtual has a default, and every new capability is announced through `capabilities()`.

### Execution contexts and per-context limits

`ScriptContextId` (`u32`, `kDefaultScriptContext == 0`) is an isolation domain with its own `ScriptLimits`: gameplay,
one context per sandboxed mod, editor tools, ... `ScriptLoadRequest::context` places a module in a context; its exports
**and the callables it creates** run under that context's limits, whoever calls them.

```cpp
host.setLimits(ScriptLimits::trustedGameplay());          // default context (0)
host.setContextLimits(kModContext, ScriptLimits::sandboxed());
ScriptLoadRequest request;
request.virtualPath = "mods/shop/main.luau";
request.payload = cysokl::toBytes(source);
request.context = kModContext;
auto handle = host.loadScriptAuto(request);
```

- `ScriptHost::setContextLimits(ctx, limits)` / `clearContextLimits(ctx)` forward to every runtime now and to runtimes
  registered later; `contextLimits(ctx)` returns the effective limits (its own, else the default context's) and
  `hasContextLimits(ctx)` whether it has its own. Context 0 is `setLimits`.
- A runtime that enforces contexts declares `ScriptRuntimeCapabilities::ExecutionContexts` and overrides
  `IScriptRuntime::setContextLimits` / `clearContextLimits`. The defaults send context 0 to `setLimits` and ignore the
  others.
- Loading or hot-reloading into a context other than 0 on a runtime **without** `ExecutionContexts` fails with
  `NotSupported`: a sandboxed mod is never silently granted the gameplay budget.

### Callables (`ScriptCallable`, `ScriptFunction<R(Args...)>`)

`VariantKind::Callable` carries a first-class function value both ways: a script closure handed to C++ (event callback,
predicate, coroutine continuation) or a C++ function handed to a script. `sizeof(Variant)` stays 32.

- `ScriptCallable` (`<cysigyr/core/ScriptCallable.h>`) is a pointer-sized handle to a reference-counted block
  `{refs, valid, ops, target}` allocated once at creation. Copying it (and the `Variant` holding it) is an atomic
  increment: no allocation. Equality is identity.
- A runtime creates its callables with `ScriptCallable::create(ops, target)`; `ops` (`ScriptCallableOps{call, destroy,
  describe}`) has static storage. `ops()` / `target()` let a runtime recognise its own callables when they come back
  (unwrap a Luau function instead of calling it through C++).
- **Invalidation**: when the target dies (script unloaded or hot-reloaded, runtime shut down) the runtime calls
  `invalidate()`; every handle then answers `InvalidState` instead of reaching freed VM state. `invalidate()` does not
  wait for a call in flight: `ops.call` must tolerate racing with the runtime's own teardown.
- `ScriptFunction<R(Args...)>` (`<cysigyr/core/ScriptFunction.h>`) is the typed C++ view: reflected methods take or
  return it (`ParamMeta::callable` and `MethodMeta::returnCallable` give the signature, exported in the schema), and
  `operator()` returns `cysokl::Result<R>`. `ScriptFunction::fromCpp(lambda)` / `makeScriptCallable(fn)` wrap C++
  functions. Arguments are passed without allocation where possible: strings as views, boxed types as pointer views.
- With `CYSIGYR_ENABLED=0`, `ScriptFunction` is a header-only `std::function` wrapper with the same call syntax.

### Diagnostics

`ScriptDiagnostic` gains a source range (`endLine`, `endColumn`, 1-based inclusive, 0 = no range) and a stable `code`
(`"luau:E0012"`), so that an editor can underline, filter, document or suppress a diagnostic without parsing `message`.

### Asynchronous debugging (DAP model)

The 0.1 model (`IScriptDebugHook::onBreakpoint` blocks the script thread and returns the next action) stays. A runtime
declaring `ScriptRuntimeCapabilities::AsyncDebugging` also supports the DAP model, used when the hook's
`supportsAsyncStops()` returns true:

1. A thread stops (breakpoint, step, pause, exception, entry): the runtime parks it and calls
   `IScriptDebugHook::onStopped(ScriptStopEvent)` on that thread. The hook only posts the event to the debugger.
2. From any thread, the debugger calls the runtime: `debugThreads`, `stackTrace(thread, start, max)`,
   `scopes(frameId)`, `variables(ref, start, count)`, `evaluate(frameId, expression)` (under the limits of the frame's
   context), `setSourceBreakpoints(path, breakpoints)` (DAP `setBreakpoints`: one `ScriptBreakpointStatus` per
   breakpoint), `setExceptionBreakMode`.
3. `debugResume(thread, action)` resumes it (`onContinued` follows); `debugPause(thread)` stops a running thread at its
   next safe point.

`ScriptBreakpoint` gains `id`, `column`, `condition`, `hitCondition` and `logMessage`; `ScriptStackFrame` gains
`frameId`, `threadId` and `column`. Finer capability bits: `Pause`, `ConditionalBreakpoints`, `HitCounts`,
`LogPoints`, `ExceptionBreakpoints`, `Evaluate`, `Variables`, `Columns`. Every new virtual answers `NotSupported` by
default. `ScriptHost::setSourceBreakpoints` routes by extension and `setExceptionBreakMode` is forwarded to every
runtime with `AsyncDebugging`, also to those registered later.

`ScriptDebugGate` (`<cysigyr/script/ScriptDebugGate.h>`) is an optional helper for this model. Most VMs (Luau,
AngelScript, Mono) only let a stopped coroutine be inspected from the thread that runs it, so the gate parks the script
thread and runs the inspection requests **on** it:

```cpp
// Script thread, at a breakpoint:
const ScriptDebugAction action = gate.park(threadId, [&] { hook->onStopped(event); });
// Debugger thread:
gate.runOnStoppedThread(threadId, [&] { frames = collectFrames(); }); // stackTrace / scopes / evaluate
gate.resume(threadId, ScriptDebugAction::StepOver);                   // debugResume
// Safe points (one relaxed atomic load when no pause is pending):
if (gate.consumePauseRequest(threadId)) { /* stop with ScriptStopReason::Pause */ }
```

`close()` releases every parked thread with `Abort` and waits for them to leave (runtime shutdown, debugger detached);
`reopen()` accepts parks again. Never call `close()`, and so never shut a runtime down, from a thread the gate holds
(`onStopped`, an inspection task): it would wait for itself, and the script's own frames are still up the stack. It
panics with a message that says so. From there, call `resume(kAllScriptThreads, ScriptDebugAction::Abort)`, and shut
down from another thread.

### Script attributes

`scriptAttribute(key, value)` on type, field, method, signal and enum builders fills `scriptAttributes`
(`ScriptAttributeSet`, pointer-sized until used) under `CYSIGYR_WITH_SCRIPT_BINDINGS`. Well-known keys
(`cysigyr::script_attr`): `script.name`, `script.library`, `script.hidden`, `deprecated`, `deprecated.since`,
`deprecated.replacement`. They are exported in the schema (`"scriptAttributes"`) for binding generators.
`TypeFlags::Namespace` marks a type that only groups static functions (`math`, `input`) and is never instantiated.

### C ABI

`cysigyr_c.h` carries callables (`CYSIGYR_VARIANT_CALLABLE`, `cysigyr_callable_create` / `_retain` / `_release` /
`_invalidate` / `_is_valid` / `_call`, `cysigyr_variant_release`), and `cysigyr_script_c.h` exposes the script host to
C: execution contexts and their limits, load / hot-reload / unload, `invoke_export`, `tick`. Runtimes stay C++ plugins;
see [CAbiAndSchemaExport.md](CAbiAndSchemaExport.md).

See [tests/ScriptExtensionsRegression.cpp](../tests/ScriptExtensionsRegression.cpp) (contexts, callables, diagnostics,
asynchronous debugging with `ScriptDebugGate`) and
[tests/CallableAndContainerRegression.cpp](../tests/CallableAndContainerRegression.cpp) for reference implementations.
