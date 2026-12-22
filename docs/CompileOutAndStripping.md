# Compile-Out & Granular Stripping

CySigyr supports full compile-out for pure-C++ builds that want zero reflection overhead, as well as granular stripping for Shipping builds.

## Switches

| Macro / CMake Option | Default | Effect when `0` / `OFF` |
| --- | --- | --- |
| `CYSIGYR_ENABLED` | `1` / `ON` | All `CYSIGYR_REFLECT*` macros expand to uninstantiated function templates (`NullTypeBuilder` / `NullEnumBuilder`, whose `scriptAttribute(...)` is a no-op too). Zero metadata bytes, zero static registrars, zero runtime linkage (`CySigyr::Headers` alone suffices). Forces all `CYSIGYR_WITH_*` flags to `0`. `ScriptFunction<R(Args...)>` becomes a header-only `std::function` wrapper with the same call syntax and `cysokl::Result<R>`, so gameplay code taking callbacks compiles unchanged. |
| `CYSIGYR_WITH_EDITOR_META` | `1` / `ON` | `CYSIGYR_EDITOR_META(...)` discards all category/tooltip/range arguments in the preprocessor (`EmptyEditorMetaTag`). `editor` and `attributes` members are physically omitted from `FieldMeta`, `TypeMeta`, `MethodMeta`, `SignalMeta`, and `EnumMeta`. |
| `CYSIGYR_WITH_SCRIPT_BINDINGS` | `1` / `ON` | `type.method<...>()` and `type.signal<...>()` return `constexpr` no-op `NullMemberBuilder` without instantiating any method/signal thunk templates. `methods` and `signals` vectors are physically omitted from `TypeMeta`, and `CySigyr::ScriptContract` is not built. The `scriptAttributes` members (0.2) of `TypeMeta`, `FieldMeta` and `EnumMeta` are omitted and `scriptAttribute(...)` discards its arguments (no string reaches the binary); the C ABI script host functions (`cysigyr_script_c.h`) return `CYSIGYR_ERR_NOT_SUPPORTED`. `ScriptCallable`, `ScriptFunction` and container types stay available (they belong to Core). |
| `CYSIGYR_WITH_SERIALIZATION_META` | `1` / `ON` | `CYSIGYR_SERIALIZATION_META(...)` expands to `EmptySerializationMetaTag` and `FieldMeta::serialization` is physically omitted. |

## Build Profile Matrix (for `CyngineBuild`)

| Profile | `ENABLED` | `EDITOR_META` | `SCRIPT_BINDINGS` | `SERIALIZATION_META` |
| --- | --- | --- | --- | --- |
| **Editor / Development** | `1` | `1` | `1` | `1` |
| **Shipping (with scripting)** | `1` | `0` | `1` | `1` |
| **Shipping (100% C++ + save/net)** | `1` | `0` | `0` | `1` |
| **Shipping (100% C++, zero reflection)** | `0` | `0` | `0` | `0` |

## Verification

- `tests/CompileOutOffTest.cpp`: compiled with `CYSIGYR_ENABLED=0` and linked **only** to `CySigyr::Headers`. Audited at binary level by `scripts/validate.py` to confirm zero reflected type/method/tooltip strings remain in the executable.
- `tests/StrippedModesTest.cpp`: compiled with `CYSIGYR_WITH_EDITOR_META=0`, `CYSIGYR_WITH_SCRIPT_BINDINGS=0`, `CYSIGYR_WITH_SERIALIZATION_META=0`. Uses C++20 `requires` `static_assert` proofs and an unreflected method parameter type to prove zero thunk instantiation, plus binary string auditing (including `scriptAttribute` values).
- `tests/CompileOutOffTest.cpp` also calls `scriptAttribute(...)` (audited strings) and the `ScriptFunction` fallback.

## ABI guard for mismatched flags

The `CYSIGYR_WITH_*` switches change the layout of `TypeMeta`, `FieldMeta`, … . Every consumer must be compiled with the same values as the Core library it links. A mismatch is now a link error instead of silent memory corruption:

- MSVC / clang-cl: `Config.h` emits `#pragma detect_mismatch` for the three switches → `LNK2038: mismatch detected for 'CYSIGYR_WITH_EDITOR_META'`.
- Other toolchains: `AbiGuard.h` makes each consumer object reference `cysigyr_abi_cfg_A<epoch>_E<e>_S<s>_Z<z>`, which Core defines only for its own combination → undefined reference.

`CYSIGYR_ABI_EPOCH` (`Config.h`) is part of the same guard: 0.2 is epoch 2 (new virtuals in `IScriptRuntime` and `IScriptDebugHook`, new members in the metadata and script structs), 0.3 is epoch 3 (new private members in `ScriptHost` and `TypeRegistry`). An object compiled against the headers of another epoch than the Core it links fails to link (`LNK2038 ... 'CYSIGYR_ABI_EPOCH'` with MSVC / clang-cl, undefined `cysigyr_abi_cfg_A3_...` elsewhere): rebuild binary plugins.

Configurations built with `CYSIGYR_ENABLED=0` carry no guard (no Core is linked).

