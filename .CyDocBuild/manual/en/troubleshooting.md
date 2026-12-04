---
id: troubleshooting
title: Troubleshooting and limits
description: Diagnose package discovery, registration, ABI and lifetime problems.
section: Guide
parent: overview
order: 80
revision: 2
---

## Package not found {#packages}

If CMake cannot find CySokl or CySigyr, point `CMAKE_PREFIX_PATH` at their installation prefixes rather than source roots. The prefix contains `lib/cmake/CySokl` or `lib/cmake/CySigyr`. Configure a fresh build directory after changing generators or toolchains. CMake does not download the packages automatically.

## A registered type is missing {#registration}

Check `staticRegistrationFailures()` for duplicate names or conflicting ownership. Confirm that the translation unit containing `CYSIGYR_REFLECT` is linked into the executable/plugin; an unreferenced object in a static archive may not be retained by the linker. Verify that reflection is enabled and that modules use the same [shared registry](doc:architecture#linking).

If `TypeId::of<T>()` fails to compile, declare its canonical name in the shared type header with `CYSIGYR_DECLARE_TYPE_NAME`. Match that name exactly in the registration.

## ABI mismatch or missing runtime symbols {#link-errors}

An ABI guard error means the consumer's metadata switches differ from the linked Core. Rebuild both with the same [profile](doc:profiles#abi). A mismatch on `CYSIGYR_ABI_EPOCH` means the consumer was compiled against the headers of another CySigyr release (0.2 is epoch 2): rebuild binary plugins against the headers of the linked library. Missing Core/ScriptContract/CAbi symbols can also mean the wrong target was linked or shared libraries were omitted from the runtime deployment.

## Invalid arguments or stale references {#lifetimes}

Inspect result/status codes before accessing values. Pass views with the correct declaring type to direct metadata calls, or let registry dispatch adjust inherited objects. Keep objects alive, copy borrowed C strings when retaining them and invalidate caches when a module/type is removed. Shared metadata ownership cannot keep a plugin DLL loaded.

Serialize concurrent access to the same signal instance from different threads. Reentrant connect/disconnect inside its emitting callback is a separate supported case.

## Scope and limitations {#limitations}

- The library is in development; its version number is not a promise of API/ABI stability.
- Language engines, language-specific bindings, generated wrappers and visual editors are external integrations.
- Runtime plugins must enforce execution limits; the host contract alone is not a sandbox.
- Reflected inheritance supports non-virtual bases. Virtual inheritance is unsupported.
- Free functions are not reflected on their own: expose them as static methods of a type flagged `TypeFlags::Namespace`.
- Registry synchronization does not synchronize reflected application objects or make raw metadata pointers permanent.
- Optional CySkalyr/CyKive CMake lookups do not prove full downstream integrations.
- Windows validation scripts cover MSVC/clang-cl. Linux, macOS and Android presets are starting configurations requiring validation on their own targets.

Report reproducible problems through the [issue tracker](https://github.com/MrMybal/CySigyr/issues), including the CySigyr version, selected flags, toolchain and a small non-private reproduction.
