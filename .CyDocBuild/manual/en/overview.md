---
id: overview
title: CySigyr
description: Reflection and scripting contracts for C++20 applications and plugins.
section: Guide
order: 0
revision: 2
previous:
next: quickstart
---

## Describe once, consume everywhere {#purpose}

CySigyr 0.2.2 provides reflection metadata and a language-independent scripting contract for the Cyngine ecosystem. Use it to expose C++ fields in an editor, invoke methods dynamically, connect signals or export a schema for external tools.

An application registers canonical type names and their public members. `TypeRegistry` resolves those descriptions; `Variant` transports values and `AnyView` / `AnyMutView` refer to existing objects. These views do not extend an object's lifetime.

Script language engines are external plugins. CySigyr supplies their contract and orchestration through `ScriptHost`; it does not include Lua, Luau, C#, AngelScript or WASM engines.

## Choose your starting point {#getting-started}

- [Build and integrate the library](doc:quickstart).
- [Choose CMake targets and linking mode](doc:architecture).
- [Declare reflected fields, methods and signals](doc:reflection).
- [Manage plugin registration and unloading](doc:hot-reload).
- [Implement a scripting runtime](doc:scripting).
- [Use the C ABI and schema export](doc:schema).
- [Configure compile-out and metadata profiles](doc:profiles).
- [Resolve common integration problems](doc:troubleshooting).

## Reading the manual {#reading}

Open `Documentation.html` with its complete `DocData/` directory beside it. The reader works from local files. Choose English or Français in the reader, browse the topic tree or use Ctrl+K to search for a type or task. Deep links preserve the page ID and explicit section ID across languages.

CySigyr is in development. Consult the repository's [version notes](https://github.com/MrMybal/CySigyr/blob/main/VERSION.md), [issue tracker](https://github.com/MrMybal/CySigyr/issues) and [limitations](doc:troubleshooting#limitations) when selecting a build for your project.

Read the [license and dependency scopes](doc:license) before distributing the library and this manual.
