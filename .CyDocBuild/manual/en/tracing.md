---
id: tracing
title: Debug with CyInsightLib
description: Capture registrations, script calls and debugger stops with the application's shared trace runtime.
section: Integration
parent: architecture
order: 75
revision: 2
---

## Enable tracing {#enable}

Tracing is optional and off by default. A normal build needs only CySokl: it neither resolves nor downloads CyInsightLib. To build an instrumented CySigyr:

```sh
python scripts/build.py --trace --examples --build-dir build/trace
```

This uses a parent-provided `CyInsightLib::CyInsightLib` target, else a shared CyInsightLib 0.1.1 package, else fetches `v0.1.1` (commit `bc844721`) from its repository. For an offline build, pass `--cyinsight-prefix <installed-prefix> --no-trace-fetch`, or `--cyinsight-source <checkout of v0.1.1>`. Add `--shared` for the DLL / shared-object flavour.

| CMake option | Default | Effect |
| --- | --- | --- |
| `CYSIGYR_TRACE` | `OFF` | Instrument the compiled sources of `CySigyr::Core` and `CySigyr::ScriptContract`. |
| `CYSIGYR_TRACE_FETCH` | `ON` | Allow the source fallback when tracing is on and no runtime target or package exists. |

With `CYSIGYR_ENABLED=OFF` there is nothing compiled to instrument: `CYSIGYR_TRACE` is ignored and no SDK is needed. The macro `CYSIGYR_TRACE_ENABLED`, exported by `CySigyr::Headers`, and the package variable `CySigyr_TRACE_ENABLED` tell how the library was built. Changing the macro in a consumer cannot instrument an already compiled library.

## Share the application's runtime {#runtime}

Every instrumented library, DLL and plugin of a process must use one shared `CyInsightLib::CyInsightLib` runtime: a static runtime is refused. Only the `.cpp` files are instrumented and the public headers never include the SDK, so the link is private and instrumented and plain consumers share one ABI.

For installed packages, put the CySigyr prefix and the runtime's prefix in `CMAKE_PREFIX_PATH`. An instrumented CySigyr package finds the runtime by itself when the parent has not provided it:

```cmake
find_package(CySigyr 0.2 CONFIG REQUIRED)
find_package(CyInsightLib 0.1.1 CONFIG REQUIRED)
target_link_libraries(app PRIVATE CySigyr::CySigyr CyInsightLib::CyInsightLib)
```

Deploy the runtime's DLL or shared object beside the application. A runtime fetched by CySigyr is installed with CySigyr when `CYSIGYR_INSTALL` is on; one provided by the parent stays the parent's responsibility. Keep its MIT notice with your distribution.

An engine that compiles CySigyr's sources itself (see `docs/BuildManifest.md`) defines `CYSIGYR_TRACE_ENABLED=1` on them and links the shared runtime. Without the definition the sources follow `CYINSIGHTLIB_ENABLED` when the build defines it (as CySokl does), and compile with tracing off otherwise.

## Start a capture {#session}

CySigyr only emits events: it never creates a session. Your application owns the session, the file and the collection schedule:

```cpp
#include <CyInsightLib/CyInsight.hpp>

cyi::Session session;
cyi::Config config;
config.file = "application.cytrace";   // empty: live collection only
config.background_thread = false;       // then call session.Pump()
std::string error;
const bool tracing = session.Start(config, error);
```

Name your threads with `CYI_THREAD_NAME` and place CySigyr's calls inside frames (`CYI_FRAME_BEGIN` / `CYI_FRAME_END`) and scopes of your own. With manual collection, call `session.Pump()` and `session.Read()` outside measured work. Join every producer thread and close every scope before `session.Stop()` and before unloading an instrumented module. CySigyr works the same without a session or after a failed start.

The runnable example is `examples/CyInsightCapture.cpp`. Built with `--trace --examples`, run `cysigyr_example_CyInsightCapture` from the build directory; its optional first argument is the output path (default `cysigyr.cytrace`). It reads its capture back with `CyInsightLib::Trace` and fails when an expected scope is missing. Built without tracing it does the same work and needs no SDK.

## Read the measurements {#events}

Scopes cover the setup and script boundaries, never per-field or per-call reflection:

| Area | Scopes |
| --- | --- |
| Registry | `CySigyr/Registry/RegisterStaticDeclarations`, `RegisterType`, `RegisterEnum`, `UnregisterModule`, `Clear` |
| Schema | `CySigyr/Schema/ExportJson`, `ComputeHash`, `CaptureSnapshot`, `Diff` |
| Script host | `CySigyr/Script/Initialize`, `Shutdown`, `RegisterRuntime`, `UnregisterRuntime`, `LoadScript`, `HotReloadScript`, `UnloadScript`, `Tick`, `ModuleUnregistered` |
| Per runtime | `CySigyr/Script/<runtime>/InvokeExport`, `CySigyr/Script/<runtime>/Tick` |
| Debugger | `CySigyr/Debug/Parked`: the time a script thread stayed stopped in `ScriptDebugGate::park`, inspection tasks included |

Per-runtime scopes use sites created when the runtime registers (category `CySigyr`). A runtime registered again under the same name, after a plugin reload, gets the same sites back, so its rows stay continuous. `CySigyr/Script/Tick` contains one `<runtime>/Tick` per runtime.

Two sampled values: `CySigyr/Registry/Types` (types in the registry last changed) and `CySigyr/Script/Runtimes` (runtimes in the host last changed). A static registration failure is also logged as a warning in category `CySigyr/Registry`.

Disabled instrumentation evaluates none of its arguments and needs no SDK header. Enabled, it adds timing overhead to the boundaries above and no allocation to `invokeExport`.

## Instrument a script runtime {#runtime-sites}

The language runtime knows the script functions, CySigyr does not. With CyInsightLib 0.1.1 a runtime creates one site per script function when it compiles a module, then opens an explicit scope around each call:

```cpp
// When compiling (cyi::MakeSite locks: never per call).
function.site = cyi::MakeSite(function.name, request.virtualPath, function.line, "MyScript");

// Per call: nested inside CySigyr/Script/<runtime>/InvokeExport.
const cyi::ScopeToken token = cyi::ScopeBegin(function.site);
// ... run the function ...
cyi::ScopeEnd(token);
```

The same name, file and line return the same site, so a hot reload keeps the rows of unchanged functions. A runtime with coroutines can give each one a logical track (`cyi::TrackCreate`, `TrackEnter`, `TrackLeave`) so a scope suspended on one thread and resumed on another stays one scope. See the SDK's [integration contract](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.md) for ownership and process-lifetime rules.

Open the finished `.cytrace` with a CyInsights version that supports format 1.1, or read it with `CyInsightLib::Trace`.
