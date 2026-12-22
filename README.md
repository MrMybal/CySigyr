<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/en/overview">Manual</a><br>
      <a href="https://github.com/MrMybal/CySigyr">Repository</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle"><strong>CySigyr</strong></td>
    <td width="300" align="right" valign="top">
      <p><sub>Library license</sub><br><a href="LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.md"><strong>0.3.0</strong></a><br><strong>IN DEVELOPMENT</strong></p>
    </td>
  </tr>
</table>

<h1 align="center">CySigyr</h1>

C++20 reflection and a language-independent scripting contract for engine, editor and plugin developers in the Cyngine ecosystem. Describe C++ types once, then inspect fields, invoke methods, connect signals and export schemas through the same metadata.

> **IN DEVELOPMENT · 0.3.0**
>
> The source tree includes changes after the initial version. Read the [version notes](VERSION.md) and [documented limitations](Documentation/Documentation.html#/en/troubleshooting/limitations) before integrating it.

## About CySigyr

CySigyr separates reflection from language execution. `TypeRegistry` provides metadata and dynamic calls; external plugins implement `IScriptRuntime` and attach to `ScriptHost`. A pure C interface supports consumers that cannot link the C++ API. Language engines and generated language bindings are separate projects.

Applications can link individual CMake targets or remove reflection at compile time. CySigyr depends on [CySokl](https://github.com/MrMybal/CySokl) and performs no network dependency downloads during CMake configuration.

## Features

- **Reflection:** explicit canonical names, XXH64 type identifiers, fields, methods, enums, signals and non-virtual inheritance.
- **Values:** a 32-byte `Variant` with small-buffer storage, non-owning `AnyView` / `AnyMutView` object views and first-class callables (`ScriptCallable`, `ScriptFunction<R(Args...)>`).
- **Module lifecycle:** module-owned registration, removal notifications and shared metadata lookups for cache management.
- **Scripting contract:** multiple external runtimes, execution contexts with their own limits, blocking and asynchronous (DAP-style) debugger interfaces, script-facing attributes.
- **Interoperability:** C99/C11-compatible header, deterministic JSON schemas and schema comparison.
- **Build profiles:** complete compile-out or selective removal of editor, scripting and serialization metadata.
- **Tracing (optional):** `CYSIGYR_TRACE` records registrations, schema exports, script calls and debugger stops with the application's shared [CyInsightLib](https://github.com/MrMybal/CyInsightLib) runtime; off by default, no SDK needed then.

---

## Installation

Build from source with a C++20 compiler, CMake 3.24+, Python 3.10+ and an installed CySokl package. Ninja is recommended. The project's scripts cover Windows (MSVC, clang-cl, Clang 23), Linux (GCC, Clang 23) and Android arm64-v8a (NDK, built only); other targets require validation of their own.

Install the library with the commands below, then consume it with `find_package(CySigyr CONFIG REQUIRED)`. To read the bilingual manual, open `Documentation/Documentation.html` from your local checkout or downloaded source archive. GitHub displays HTML source rather than running this reader.

## Source, build and required libraries

```sh
git clone https://github.com/MrMybal/CySigyr.git
cd CySigyr
python scripts/build.py --config Release --install-prefix build/my-prefix
```

The helper configures, builds, runs the enabled tests and installs the package. It finds Visual Studio on Windows. CySokl, CySkalyr and CyKive come from the official prefixes of their sibling checkouts (`../CySokl/build/install`, `install-shared` with `--shared`, `install-linux[-shared]` on Linux; `python scripts/prefixes.py` lists them); each must announce its checkout's version, no version is pinned. `--deps` builds them from their latest commit instead (`scripts/deps.py`, into `build/deps`); `--cysokl-prefix` or `CYSOKL_PREFIX` names another installation. CySigyr's own official prefixes (`build/install`, `install-shared`, `install-linux`, `install-linux-shared`, `install-android-arm64-v8a`) are published by `python scripts/install_prefixes.py`, which builds, tests and checks each package with `tests/consumer` before copying it over the prefix. `python scripts/validate_cyngine.py [--wsl]` builds and tests under Cyngine's conditions (Clang 23, four build tiers); see [docs/BuildManifest.md](docs/BuildManifest.md).

```cmake
find_package(CySigyr 0.3 CONFIG REQUIRED)
target_link_libraries(MyApplication PRIVATE CySigyr::CySigyr)
```

| Target | Purpose |
| --- | --- |
| `CySigyr::Headers` | Headers and compile-out stubs; sufficient when `CYSIGYR_ENABLED=0` |
| `CySigyr::Core` | Reflection registry, values and schema export |
| `CySigyr::ScriptContract` | External runtime and debugger contracts, plus `ScriptHost` |
| `CySigyr::CAbi` | Pure C interface |
| `CySigyr::CySigyr` | Umbrella target, reduced to Headers when reflection is disabled |

The program owns the global registry: nothing is registered before `main`, and nothing stays allocated after the registry is destroyed. Install one at the top of `main` (`cysigyr::GlobalRegistryScope registry;`), or make a `TypeRegistry`, pass it to `TypeRegistry::installGlobal` and call `registerStaticDeclarations()`.

Use `--shared` for shared libraries. For plugins sharing the global registry across DLLs, build and link the same shared CySigyr libraries throughout the process. See the [integration guide](Documentation/Documentation.html#/en/architecture/linking) and [build profiles](Documentation/Documentation.html#/en/profiles).

---

## License

CySigyr uses the [MIT License](LICENSE), copyright © 2026 MrMybal CyberAlien.

| Library · source | License · terms | Use / scope |
| --- | --- | --- |
| [CySokl](https://github.com/MrMybal/CySokl) | [MIT](https://github.com/MrMybal/CySokl/blob/main/LICENSE) | Required C++ foundation library |
| [CySkalyr](https://github.com/MrMybal/CySkalyr) | [MIT](https://github.com/MrMybal/CySkalyr/blob/main/LICENSE) | Optional CMake package lookup; disabled by default |
| [CyKive](https://github.com/MrMybal/CyKive) | [MIT](https://github.com/MrMybal/CyKive/blob/main/LICENSE) | Optional CMake package lookup; disabled by default |
| [CyInsightLib](https://github.com/MrMybal/CyInsightLib) | [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE) | Optional shared trace runtime (`CYSIGYR_TRACE`); disabled by default |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT and bundled reader notices](Documentation/DocData/THIRD_PARTY_NOTICES.txt) | Documentation generation and distributed reader; no C++ runtime dependency |

Preserve the complete license texts and notices supplied with each component. This table is an index of their scope.

## References and links

- [English manual](Documentation/Documentation.html#/en/overview) · [French manual](Documentation/Documentation.html#/fr/overview)
- [C++ reflection example](examples/BasicReflectionAndInvoke.cpp)
- [External runtime example](examples/MockScriptRuntimePlugin.cpp)
- [Consumer integration contract](docs/ConsumerHandoff.md)
- [Version notes](VERSION.md) · [Issue tracker](https://github.com/MrMybal/CySigyr/issues)

<details>
<summary><strong>AI Usage</strong></summary>

- [Documentation sidecar](Documentation/DocAI.md) — documentation entry points and authoring contract.
- [Library integration](docs/ConsumerHandoff.md) — CMake targets, module lifecycle and downstream contracts.

</details>
