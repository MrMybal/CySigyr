# CySigyr Validation & Benchmark Report

Validated via `python scripts/validate.py` on Windows x64 (MSVC 19.40 + Clang 19.1.5 `clang-cl`, `/W4 /WX`).

## Test Matrix

Version 0.3.0, 2026-12-22.

| Configuration | Compiler / Flags | Tests | Result |
| --- | --- | --- | --- |
| Release Static + Examples + Measurements | MSVC `cl` `/W4 /WX` | 29/29 + Measurements + Binary Audit + `find_package` | PASS |
| Release Shared (DLL) + Cross-DLL Registry | MSVC `cl` `/W4 /WX` | 30/30 + `find_package` (shared) | PASS |
| RelWithDebInfo + ASan + UBSan | `clang-cl` `-fsanitize=address,undefined -fno-sanitize-recover=all /W4 /WX` | 29/29 | PASS |
| Project-wide `CYSIGYR_ENABLED=OFF` | MSVC `cl` `/W4 /WX` | 4/4 (`CompileOutOffTest`, Demo, trace checks) | PASS |
| Release Static + `CYSIGYR_TRACE=ON` (CyInsightLib 0.1.1) | MSVC `cl` `/W4 /WX` | 30/30 + `find_package` (trace) | PASS |
| Cyngine's tiers Debug, Development, Test, Shipping, and Test as a unity build, on Windows and on Linux (`scripts/validate_cyngine.py --wsl`) | Clang 23.1.7, `CYSIGYR_CYNGINE_STRICT` | 29/29 in each of the 10 | PASS |
| ThreadSanitizer, Linux | GCC 13 `-fsanitize=thread` | 13 test programs, no race | PASS |

## Compile-Out & Stripping Binary Audits

- `cysigyr_compile_out_off_test.exe` (linked ONLY to `CySigyr::Headers`, `CYSIGYR_ENABLED=0`): verified 0 occurrences of reflected canonical names, method names, and editor tooltips in the final binary.
- `cysigyr_stripped_modes_test.exe` (`CYSIGYR_WITH_EDITOR_META=0`, `CYSIGYR_WITH_SCRIPT_BINDINGS=0`, `CYSIGYR_WITH_SERIALIZATION_META=0`): verified via C++20 `static_assert` structural stripping checks, unreflected method parameter non-instantiation, and 0 occurrences of stripped editor/method literals in the binary.

## Hot-Path Latency & Zero-Allocation Measurements

Measured over 500,000 iterations per operation (Windows x64 Release, MSVC 19.40) with `cysokl::AllocatorHooks` counting every heap allocation:

| Operation | Latency (ns/op) | Heap Allocations |
| --- | ---: | ---: |
| `FieldMeta::get` (`f32`) | ~12.3 ns | **0** |
| `FieldMeta::set` (`f32`) | ~8.3 ns | **0** |
| `FieldMeta::get` (`DVec3`, 24B SBO) | ~6.5 ns | **0** |
| `FieldMeta::set` (`DVec3`, 24B SBO) | ~4.9 ns | **0** |
| `MethodMeta::invoke` (2 args) | ~35.5 ns | **0** |
| `MethodMeta::invoke` (default arg on stack) | ~68.2 ns | **0** |
| `Signal::emit` (typed -> raw listener) | ~20.0 ns | **0** |
| `SignalMeta::emit` (dynamic -> raw listener) | ~24 ns (0.3.0 checks the arguments first) | **0** |

Dispatch from several threads, each on an object of its own (2026-12-22, 24 logical cores, best of 8 runs of the 0.2.2
and 0.3.0 programs taken in turn; time of one call as each thread sees it):

| Operation | Version | 1 thread | 4 threads | 8 threads |
| --- | --- | ---: | ---: | ---: |
| `TypeRegistry::getField` (own, name) | 0.2.2 | 25.9 ns | 213.6 ns | 561.6 ns |
| | 0.3.0 | 27.4 ns | 28.2 ns | 35.9 ns |
| `TypeRegistry::getField` (2 bases up, id) | 0.2.2 | 23.6 ns | 188.9 ns | 515.8 ns |
| | 0.3.0 | 24.1 ns | 26.6 ns | 28.6 ns |
| `TypeRegistry::setField` (2 bases up, name) | 0.2.2 | 22.1 ns | 89.2 ns | 248.1 ns |
| | 0.3.0 | 22.7 ns | 25.8 ns | 30.7 ns |
| `TypeRegistry::invokeConst` (2 bases up, id) | 0.2.2 | 32.8 ns | 147.1 ns | 261.3 ns |
| | 0.3.0 | 32.1 ns | 33.7 ns | 39.1 ns |
