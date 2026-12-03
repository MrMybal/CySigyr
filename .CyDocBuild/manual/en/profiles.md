---
id: profiles
title: Compile-out and metadata profiles
description: Select reflection features consistently across the library and its consumers.
section: Integration
parent: architecture
order: 70
revision: 1
---

## Configure a profile {#switches}

Set these options at CMake configuration time. They default to `ON`.

| CMake option | Effect when OFF |
| --- | --- |
| `CYSIGYR_ENABLED` | Removes reflection registration and runtime targets; the umbrella target becomes Headers |
| `CYSIGYR_WITH_EDITOR_META` | Removes editor categories, tooltips, ranges and related metadata members |
| `CYSIGYR_WITH_SCRIPT_BINDINGS` | Removes method/signal binding thunks and metadata; ScriptContract is not built |
| `CYSIGYR_WITH_SERIALIZATION_META` | Removes serialization metadata |

| Application profile | Enabled | Editor | Scripting | Serialization |
| --- | --- | --- | --- | --- |
| Editor / development | ON | ON | ON | ON |
| Shipping with scripts | ON | OFF | ON | ON |
| C++ with save/replication metadata | ON | OFF | OFF | ON |
| C++ without reflection | OFF | OFF | OFF | OFF |

For example, configure a library without editor metadata:

```sh
cmake -S . -B build/shipping -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=../CySokl/build/install -DCYSIGYR_WITH_EDITOR_META=OFF
```

## Remove all reflection {#disabled}

Configure the library with `CYSIGYR_ENABLED=OFF`, or link a consumer only to `CySigyr::Headers` and define `CYSIGYR_ENABLED=0` for that consumer. Reflection blocks remain syntactically valid but produce no registered metadata or runtime linkage. CySokl remains a header dependency of the exported Headers target.

Use the macro wrappers for editor/serialization metadata so their arguments are discarded in stripped profiles. Disabling script bindings neutralizes method/signal builder calls without instantiating their runtime thunks.

## Keep ABI flags consistent {#abi}

The three `CYSIGYR_WITH_*` metadata flags change public layouts. Build every runtime-linked consumer with the same values as Core, preferably through its exported targets. A mismatched configuration produces MSVC/clang-cl `LNK2038` diagnostics or an undefined `cysigyr_abi_cfg_E*_S*_Z*` symbol on other toolchains.

Build separate installation prefixes for different profiles. Reconfigure all dependent modules together after changing a flag. A header-only consumer with reflection completely disabled does not link Core and carries no Core ABI guard.
