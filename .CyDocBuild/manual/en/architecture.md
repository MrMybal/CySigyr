---
id: architecture
title: Targets and architecture
description: Select the layers needed by your application and share the registry across modules.
section: Integration
parent: overview
order: 20
revision: 1
---

## Layers {#layers}

```diagram
{"type":"flow","title":"Reflection consumers","description":"Application declarations feed the registry, which serves editors, scripting plugins and schema tools.","nodes":[{"id":"app","label":"C++ declarations","x":0,"y":0},{"id":"registry","label":"TypeRegistry","x":240,"y":0},{"id":"consumers","label":"Editors and plugins","x":480,"y":0}],"edges":[{"from":"app","to":"registry","label":"register"},{"from":"registry","to":"consumers","label":"inspect / invoke"}]}
```

| CMake target | Role and dependency |
| --- | --- |
| `CySigyr::Headers` | Configuration, identifiers, views and macros; depends on `CySokl::CySokl` |
| `CySigyr::Core` | Values, reflection metadata, registry and schema export; uses Headers |
| `CySigyr::ScriptContract` | Runtime/debugger interfaces and `ScriptHost`; uses Core |
| `CySigyr::CAbi` | Pure C interface; uses Core |
| `CySigyr::CySigyr` | Available runtime layers, or Headers alone when disabled |

## Static or shared linking {#linking}

The default static build suits a monolithic executable. If a host and plugins must share `TypeRegistry::global()`, build with `CYSIGYR_BUILD_SHARED=ON` and link every participating module to the same shared libraries. Separate static copies create separate registries.

Deploy `cysigyr_core`, `cysigyr_script` and `cysigyr_cabi` shared libraries for the targets you use. CMake exports propagate the shared-library definitions. Do not mix libraries with different [metadata flags](doc:profiles#abi).

Use the installed package through `find_package(CySigyr CONFIG REQUIRED)` or add its sources to a parent build after supplying `CySokl::CySokl`. CMake never fetches dependencies from the network. Optional `CYSIGYR_WITH_CYSKALYR` and `CYSIGYR_WITH_CYKIVE` package lookups are disabled by default; enabling a lookup is not a complete downstream integration.

## Ownership and concurrency {#ownership}

`Variant` is 32 bytes with 8-byte alignment. Its small-buffer storage covers common primitive values and short owned strings. Longer owned strings may allocate. `AnyView` and `AnyMutView` are 16-byte non-owning views; callers own the underlying objects.

Registry operations synchronize their metadata tables. Shared lookup results retain metadata during dispatch, but do not retain the reflected C++ object or keep its plugin DLL loaded. Synchronize concurrent mutations of the same object and follow the [module shutdown sequence](doc:hot-reload#unload).

Calls into scripting runtimes occur outside `ScriptHost` locks. Individual runtimes still determine their execution-thread requirements. Synchronize signal operations across threads; reentrant changes made by a callback on its emitting thread are supported.
