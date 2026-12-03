---
id: hot-reload
title: Module lifecycle and hot reload
description: Register plugin-owned metadata and coordinate safe DLL unloading.
section: Integration
parent: architecture
order: 40
revision: 1
---

## Register module-owned types {#registration}

Use a stable `ModuleId` for a reloadable module. A registration scope removes its entries when destroyed:

```cpp
const auto module = cysigyr::ModuleId::fromName("GameplayPlugin");
cysigyr::ModuleRegistrationScope scope(cysigyr::TypeRegistry::global(), module);
scope.reflect<Health>("game.Health", [](auto& type) {
    type.template field<&Health::hp>("hp", 1);
});
```

This example assumes the `Health` type from the reflection guide. Use the scope as an alternative to its static registration. For static registrations in a plugin, set `CYSIGYR_CURRENT_MODULE_NAME` to its quoted canonical module name on that target.

## Unload in a controlled order {#unload}

1. Stop new calls into the plugin and wait for outstanding work to finish.
2. Stop/unload its scripts and release objects whose methods or destructors live in the DLL.
3. Disconnect module-owned callbacks from long-lived host signals with `disconnectModule(module)`.
4. Destroy the registration scope, or call `TypeRegistry::unregisterModule(module)`, while the DLL is still loaded.
5. Invalidate application caches and release retained metadata before unloading the DLL.

Registry notifications execute outside its lock while removed metadata is still alive. `ScriptHost` forwards invalidation to registered runtimes. Shared metadata ownership preserves descriptions; it cannot preserve executable code after the operating system unloads a DLL. The application owns the quiescence and object-lifetime protocol.

## Maintain caches {#caches}

Use `findTypeShared`, `findEnumShared` or shared snapshot/lookup results when unregistration can occur concurrently. Raw pointers from `findType()` and `findEnum()` are valid only until the entry is unregistered.

`generation()` changes whenever the registered set changes. Compare it to invalidate binding/schema caches. Registry listeners implement `IModuleLifecycleListener::onModuleUnregistered(ModuleId)` and can override `onTypeUnregistered(TypeId, ModuleId)` for individual removals. The default type notification forwards to module invalidation. External `IScriptRuntime` implementations receive module invalidation through `ScriptHost`.

Static registrars use owner-checked removal so an older module does not remove a replacement entry owned by another module. This does not replace the host's coordinated shutdown sequence.
