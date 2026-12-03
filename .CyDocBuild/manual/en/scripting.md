---
id: scripting
title: External scripting runtimes
description: Implement IScriptRuntime, route scripts and enforce execution limits.
section: Public API
parent: architecture
order: 50
revision: 1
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
| `setDebugHook`, `addBreakpoint`, `clearBreakpoints` | Integrate debugging |
| `onModuleUnregistered` | Invalidate cached metadata and module bindings |

Use the repository's [mock runtime](https://github.com/MrMybal/CySigyr/blob/main/examples/MockScriptRuntimePlugin.cpp) as a complete implementation example. It demonstrates the contract rather than a production language engine.

## Host lifecycle {#host}

Initialize `ScriptHost` with `TypeRegistry::global()`, register the runtime instances, then use `loadScriptAuto` to select by extension or route explicitly to a runtime. Keep returned handles for `invokeExport` and unloading. Call `tick(deltaSeconds)` from the application's chosen execution thread and `shutdown()` before releasing runtime dependencies.

Runtime callbacks run outside host locks and can reenter host/registry methods. Handles retain generation checks across shutdown/reinitialization; old handles remain invalid. `runtimeNames()` returns owned strings. Respect the threading constraints of your chosen language engine.

## Limits and debugging {#limits}

`ScriptExecutionLimits` (also named `ScriptLimits`) describes instruction, memory, call-depth and wall-clock budgets plus permission flags for file I/O, network access and native FFI. Zero numeric limits mean unlimited. Start with `sandboxed()` or configure a profile explicitly.

The host forwards these settings; each external runtime must enforce them. Registering a limit does not create an operating-system sandbox. Report violations through `IScriptDebugHook::onLimitExceeded` and provide meaningful diagnostics.

Breakpoints can identify source lines or visual graph `nodeId` values. Forward debug hooks and breakpoint changes consistently, including runtimes registered after configuration. Follow [module invalidation rules](doc:hot-reload#caches) when reflected types disappear.
