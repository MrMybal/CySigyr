---
id: scripting
title: External scripting runtimes
description: Implement IScriptRuntime, route scripts and enforce execution limits.
section: Public API
parent: architecture
order: 50
revision: 2
---

## Implement the runtime contract {#contract}

Link `CySigyr::ScriptContract` and implement `cysigyr::IScriptRuntime`, declared in `<cysigyr/script/ScriptRuntime.h>`. The language engine, compiler, bytecode and generated bindings belong to your plugin.

| Methods | Responsibility |
| --- | --- |
| `runtimeName`, `fileExtension` | Identify the runtime and its script extension |
| `capabilities` | Declare supported runtime features |
| `initialize`, `shutdown` | Bind to the registry and release runtime state |
| `loadScript`, `hotReloadScript`, `unloadScript` | Manage script modules and diagnostics |
| `tick`, `invokeExport` | Advance execution and invoke exported functions |
| `setLimits`, `stats` | Apply quotas and expose telemetry |
| `setContextLimits`, `clearContextLimits` | Apply the limits of each [execution context](doc:scripting#contexts) |
| `setDebugHook`, `addBreakpoint`, `clearBreakpoints` | Integrate debugging |
| `debugResume`, `debugPause`, `stackTrace`, `scopes`, `variables`, `evaluate`, `setSourceBreakpoints` | Serve an [asynchronous debugger](doc:scripting#async-debugging) |
| `onModuleUnregistered` | Invalidate cached metadata and module bindings |

Use the repository's [mock runtime](https://github.com/MrMybal/CySigyr/blob/main/examples/MockScriptRuntimePlugin.cpp) as a complete implementation example. It demonstrates the contract rather than a production language engine.

## Host lifecycle {#host}

Initialize `ScriptHost` with `TypeRegistry::global()`, register the runtime instances, then use `loadScriptAuto` to select by extension or route explicitly to a runtime. Keep returned handles for `invokeExport` and unloading. Call `tick(deltaSeconds)` from the application's chosen execution thread and `shutdown()` before releasing runtime dependencies.

Runtime callbacks run outside host locks and can reenter host/registry methods. Handles retain generation checks across shutdown/reinitialization; old handles remain invalid. `runtimeNames()` returns owned strings. Respect the threading constraints of your chosen language engine.

## Limits and debugging {#limits}

`ScriptExecutionLimits` (also named `ScriptLimits`) describes instruction, memory, call-depth and wall-clock budgets plus permission flags for file I/O, network access and native FFI. Zero numeric limits mean unlimited. Start with `sandboxed()` or configure a profile explicitly.

The host forwards these settings; each external runtime must enforce them. Registering a limit does not create an operating-system sandbox. Report violations through `IScriptDebugHook::onLimitExceeded` and provide meaningful diagnostics.

Breakpoints can identify source lines or visual graph `nodeId` values. Forward debug hooks and breakpoint changes consistently, including runtimes registered after configuration. Follow [module invalidation rules](doc:hot-reload#caches) when reflected types disappear.

## Execution contexts {#contexts}

A `ScriptContextId` (`u32`, `kDefaultScriptContext` is 0) is an isolation domain with its own limits: gameplay, one context per sandboxed mod, editor tools. Set `ScriptLoadRequest::context` when loading a module; its exports and the callables it creates run under that context's limits, whoever calls them. `ScriptHost::setContextLimits` and `clearContextLimits` forward changes to every runtime, including runtimes registered later; `contextLimits` returns the effective limits and a context without limits of its own uses the default context's.

A runtime enforces contexts by declaring `ScriptRuntimeCapabilities::ExecutionContexts` and overriding `setContextLimits` / `clearContextLimits`. Loading or hot-reloading into another context than 0 on a runtime without that capability fails with `NotSupported`, so a sandboxed module is never silently given the default budget.

## Callables {#callables}

`VariantKind::Callable` carries a `ScriptCallable`: a script closure handed to C++ or a C++ function handed to a script. It is a pointer-sized, reference-counted handle; copying it allocates nothing and `sizeof(Variant)` stays 32. A runtime creates its callables with `ScriptCallable::create(ops, target)`, where `ScriptCallableOps` has static storage, and calls `invalidate()` when the target dies (unload, hot reload, shutdown). Later calls return `InvalidState` instead of touching freed state. `invalidate()` does not wait for a call already running, so the runtime's `call` must check its own liveness.

C++ code uses the typed view `ScriptFunction<R(Args...)>`: reflected methods take or return it, and calling it returns `cysokl::Result<R>`. Wrap C++ functions with `ScriptFunction::fromCpp` or `makeScriptCallable`. With `CYSIGYR_ENABLED=0` it becomes a plain `std::function` wrapper with the same call syntax.

## Asynchronous debugging {#async-debugging}

The blocking model, where `onBreakpoint` blocks the script thread and returns the next action, remains available. Runtimes declaring `AsyncDebugging` also support a DAP-style model when the hook's `supportsAsyncStops()` returns true: the runtime parks the stopped thread and calls `onStopped`; the debugger then calls `debugThreads`, `stackTrace`, `scopes`, `variables` and `evaluate` from its own thread, and resumes with `debugResume` or stops a running thread with `debugPause`. `ScriptHost::setSourceBreakpoints` routes DAP breakpoint sets by extension and `setExceptionBreakMode` reaches every runtime with the capability. Every new request returns `NotSupported` by default.

`ScriptDebugGate` helps implement this model: `park` blocks the script thread, `runOnStoppedThread` runs inspection tasks on the parked thread (most virtual machines require it), `resume` releases it, `requestPause` / `consumePauseRequest` handle pauses at safe points and `close` releases every parked thread with `Abort`. Never call `close` from a parked thread (`onStopped`, an inspection task): it panics, since it would wait for itself. Use `resume(kAllScriptThreads, ScriptDebugAction::Abort)` there.

Diagnostics carry a source range (`endLine`, `endColumn`) and a stable `code` for editors.
