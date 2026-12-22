# Build manifest

What a project that compiles CySigyr's sources with its own build system (Cyngine does) must
know. `CMakeLists.txt` is the reference; this file says the same thing in words and must be kept
in step with it.

## Sources

Every file below is C++20 and compiles with the same options. None needs an option of its own:
no SIMD kernel, no file excluded on a platform. One C11 file exists, in the tests only
(`tests/CAbiPureCTest.c`, proving that `cysigyr_c.h` is plain C).

```text
Core (CySigyr::Core) — reflection, registry, schema export
src/core/Version.cpp
src/core/Variant.cpp
src/reflect/EnumMeta.cpp
src/reflect/MethodMeta.cpp
src/reflect/SignalMeta.cpp
src/reflect/TypeMeta.cpp
src/reflect/TypeRegistry.cpp
src/schema/SchemaExporter.cpp

Script contract (CySigyr::ScriptContract) — only with CYSIGYR_WITH_SCRIPT_BINDINGS=1
src/script/ScriptHost.cpp
src/script/ScriptDebugGate.cpp

C ABI (CySigyr::CAbi)
src/c_api/cysigyr_c.cpp
src/c_api/cysigyr_script_c.cpp
```

Include directory: `include/`. Public headers never include an operating-system header. Private
headers beside the sources: `src/c_api/CAbiInternal.h`, `src/core/Trace.h` (tracing macros, found
through relative includes).

Grouping sources (unity build): supported. Each target's sources compile as one translation unit
(CMake `UNITY_BUILD`, batch size 0); `scripts/validate_cyngine.py` checks it with Clang 23 in the
Test tier on Windows and Linux, tests passing.

## Definitions

| Definition | Where | Value |
|---|---|---|
| `CYSIGYR_CORE_BUILDING=1` | Core sources only | Exports of the shared build; harmless in the static one. |
| `CYSIGYR_SCRIPT_BUILDING=1` | `ScriptHost.cpp` only | Same, for the script contract. |
| `CYSIGYR_CABI_BUILDING=1` | `cysigyr_c.cpp` only | Same, for the C ABI. |
| `CYSIGYR_SHARED=1` | CySigyr and every user | Only when CySigyr is built as shared libraries. |
| `CYSIGYR_ENABLED` | every user | Default 1. 0 compiles every `CYSIGYR_REFLECT` away (headers only, no runtime). |
| `CYSIGYR_WITH_EDITOR_META`, `CYSIGYR_WITH_SCRIPT_BINDINGS`, `CYSIGYR_WITH_SERIALIZATION_META` | CySigyr and every user, same value everywhere | Default 1. A mismatch between objects is a link error (`#pragma detect_mismatch`, MSVC / clang-cl). |
| `CYSIGYR_WITH_CYSKALYR=1`, `CYSIGYR_WITH_CYKIVE=1` | every user | Optional integrations (definition only; link CySkalyr / CyKive). |
| `CYSIGYR_TRACE_ENABLED` | CySigyr sources, optional | When not defined, follows `CYINSIGHTLIB_ENABLED` (0 when neither is defined). 1 instruments the `.cpp` files with CyInsightLib 0.1.1 (`src/core/Trace.h`); they then need the SDK headers and the application's shared `CyInsightLib::CyInsightLib` runtime. Public headers never read it: objects built with and without it link together. |
| `CYSIGYR_CURRENT_MODULE_NAME` | per module, optional | A string literal, e.g. `"game.plugin"`. The module of every plain `CYSIGYR_REFLECT` / `CYSIGYR_REFLECT_ENUM` of the translation unit (`ModuleId::fromName` of it); without it, `cysigyr.default`. Set it per plugin so that `TypeRegistry::unregisterModule` removes that plugin's types alone. `CYSIGYR_REFLECT_IN_MODULE` overrides it for one declaration. |

CySigyr follows CySokl for assertions and sets no `CYSIGYR_HAS_...` definition. Its trace macros
(`CYSIGYR_TRACE_*`) are private to its sources.

## Shader programs

None.

## System libraries

None beyond the C++ standard library (and what CySokl links: `pthread` on Linux).

## Dependencies

| Library | Required | Version |
|---|---|---|
| CySokl | yes | Latest commit of its repository: no version is pinned. |
| CySkalyr | only with `CYSIGYR_WITH_CYSKALYR` | Latest commit. |
| CyKive | only with `CYSIGYR_WITH_CYKIVE` | Latest commit. |
| CyInsightLib | only with `CYSIGYR_TRACE_ENABLED=1` | 0.1.1, shared runtime (the one the application and its other modules use). |

`find_package(CySokl)` carries no version. Each sibling checkout (`../CySokl`, `../CySkalyr`,
`../CyKive`, or `CYSOKL_SOURCE_DIR`, `CYSKALYR_SOURCE_DIR`, `CYKIVE_SOURCE_DIR`) publishes official
prefixes under its `build/`: `install`, `install-shared` (Windows), `install-linux`,
`install-linux-shared`, `install-android-arm64-v8a`. `build.py`, `validate.py`, `build_android.py` and
`install_prefixes.py` build against the prefixes of the same name (`scripts/prefixes.py`), each of
which must announce its checkout's version. `scripts/deps.py` builds the three from their checkouts
instead (`build.py --deps`, `validate.py --deps-from-source`) and `validate_cyngine.py` always does,
with the engine's toolchain and tier. The revisions a release was validated against are in
`VERSION.md`.

CySigyr publishes its own prefixes under the same five names with `scripts/install_prefixes.py`:
Release, both optional integrations on, tests built and run (Android: built), the package installed
into `<prefix>.staging` and checked there by `tests/consumer` (configured with the expected version,
warnings as errors, run except on Android) before its files are copied over the official prefix.
An official prefix is never deleted. The installed package finds CySkalyr and CyKive again
(`find_dependency`) when it was built with them; on Linux each shared library carries a run path to
its own directory and to the shared CySokl / CySkalyr it was linked with.

## Compiler warnings

The sources compile without warning under `/W4 /WX` (clang-cl, cl) and
`-Wall -Wextra -Wpedantic -Werror` (Clang, GCC), plus `-Wconversion -Wsign-conversion -Wshadow`.
One exception: `CYSIGYR_REFLECT` and `CYSIGYR_REFLECT_ENUM` rely on `__COUNTER__`, which Clang 23
reports under `-Wpedantic` as a C2y extension (`-Wc2y-extensions`). CySigyr's CMake adds
`-Wno-c2y-extensions` when the compiler knows the option (`check_cxx_compiler_flag` on the
positive form); every translation unit that uses those macros needs it too. `__LINE__` is no
substitute: two declarations on one line would collide.

## Threads, allocations, process

- CySigyr creates no thread. The registry is thread-safe for the threads its user runs.
- **Nothing happens before `main`.** A `CYSIGYR_REFLECT` makes a static object that links itself
  into a list (`detail::StaticDeclaration`): no allocation, no registry. The host makes a
  `TypeRegistry`, installs it (`TypeRegistry::installGlobal`) and calls
  `registerStaticDeclarations()`, which applies the declarations sorted by canonical name then
  module id: the result does not depend on the link order (a duplicate name keeps the lower module
  id). `GlobalRegistryScope` does the three steps for a program without a host of its own.
- **Nothing is left after the host stops.** The library owns no registry: `TypeRegistry::global()`
  returns the installed one and panics (`CY_PANIC`) when none is. Destroying a registry
  uninstalls it and frees all it holds. A declaration constructed while a global registry is
  installed (a module loaded at run time) registers there at once and leaves on destruction.
- The C ABI keeps two per-thread buffers (last returned string, pending schema JSON):
  `cysigyr_release_thread_buffers()` frees them; the host calls it when it stops.
  `cysigyr_global_registry()` returns NULL while no registry is installed.
- No process is started, nothing is downloaded at configuration or at run time.

## Tests

One executable per suite.

| Suite | Source |
|---|---|
| `cysigyr_contracts` | `tests/Contracts.cpp` |
| `cysigyr_reflection_regression` | `tests/ReflectionRegression.cpp` |
| `cysigyr_hot_reload_regression` | `tests/HotReloadModuleRegression.cpp` |
| `cysigyr_field_offset_regression` | `tests/FieldOffsetRegression.cpp` (replaces global `operator new`) |
| `cysigyr_static_declaration_regression` | `tests/StaticDeclarationRegression.cpp` (replaces global `operator new`; no auto-registered test cases, so that nothing allocates before `main`; in a Windows DLL build the DLL keeps its own `operator new`, so the "nothing left after a registry" count is checked by the static build only) |
| `cysigyr_static_order_ab`, `cysigyr_static_order_ba` | `tests/static_order/*.cpp`, the same three sources in opposite link orders |
| `cysigyr_method_result` | `tests/MethodResultRegression.cpp`: methods that return `cysokl::Status` / `cysokl::Result<T>` |
| `cysigyr_module_name_regression` | `tests/ModuleNameRegression.cpp`, with `CYSIGYR_CURRENT_MODULE_NAME="tests.named_module"` |
| `cysigyr_script_contract_regression` | `tests/ScriptContractRegression.cpp` (script bindings) |
| `cysigyr_script_extensions_regression` | `tests/ScriptExtensionsRegression.cpp` (script bindings): execution contexts, runtime callables, diagnostic ranges, asynchronous debugging with `ScriptDebugGate` |
| `cysigyr_callable_container_regression` | `tests/CallableAndContainerRegression.cpp` (replaces global `operator new`): `ScriptCallable` / `ScriptFunction`, `const T&` binding, container types (`MapOps`, `BoxingOps`), script attributes |
| `cysigyr_stripped_modes_test` | `tests/StrippedModesTest.cpp` plus the Core sources, compiled with every `CYSIGYR_WITH_*` at 0 |
| `cysigyr_trace_follows_cyinsight` (`_on` with tracing) | `tests/TraceFollowsCyInsight.cpp`, without `CYSIGYR_TRACE_ENABLED`: compile-time check that the sources follow `CYINSIGHTLIB_ENABLED` |
| `cysigyr_compile_out_off_test` | `tests/CompileOutOffTest.cpp`, `CYSIGYR_ENABLED=0`, headers only |
| `cysigyr_schema_and_cabi_regression` | `tests/SchemaAndCAbiRegression.cpp` + `tests/CAbiPureCTest.c` (C11; callables and script host from C) |
| `cysigyr_audit_regression` | `tests/AuditRegression.cpp` |
| `cysigyr_audit_20261222_regression` | `tests/Audit20261222Regression.cpp` (script bindings): findings of the 2026-12-22 audit |
| `cysigyr_debug_gate_closed_from_parked`, `_from_task` | the same program, in a process of its own: `ScriptDebugGate::close` from a thread the gate holds must panic |
| `cysigyr_refuses_view_return` (`_off` with `CYSIGYR_ENABLED=0`) | `tests/compile_fail/ScriptFunctionViewReturn.cpp`, which must not compile, and must say why |
| `cysigyr_refuses_callable_reference` | `tests/compile_fail/ReferenceToScriptFunction.cpp`: a `T&` parameter that a typed pointer cannot designate must not compile |
| `cysigyr_shared_registry_across_dlls` | `tests/SharedRegistryAcrossDlls.cpp` + plugin `tests/SharedModulePlugin.cpp` (shared build only) |

Measurements: `tests/Measurements.cpp` (`cysigyr_measurements`, checks zero allocation on the
hot paths).

## Building under Cyngine's conditions

`CYSIGYR_CYNGINE_STRICT=ON` applies the engine's options to every CySigyr target (Clang only):
`/W4 /WX /Zi /clang:-ffp-contract=off /clang:-fno-fast-math`, `/MD`,
`_ITERATOR_DEBUG_LEVEL=0` with clang-cl; `-Werror -g -fno-omit-frame-pointer -ffp-contract=off
-fno-fast-math -fuse-ld=lld` and a static libstdc++ in executables with Clang.
`CYSIGYR_CYNGINE_TIER=Debug|Development|Test|Shipping` adds the tier's optimisation and
definitions (`CYNGINE_BUILD_<TIER>`, `CYNGINE_ASSERTS`, `NDEBUG` in Test and Shipping, ThinLTO in
Shipping) and implies the strict options.

`scripts/validate_cyngine.py` builds CySokl, CySkalyr and CyKive (latest commits) for each tier
with the engine's toolchain file, then CySigyr with its tests, examples, measurements and both
optional integrations, and runs everything, on Windows and (with `--wsl`) on Linux, plus one
unity build. The engine must have been prepared on the machine (`CyngineCore/Scripts/Setup.ps1`).
