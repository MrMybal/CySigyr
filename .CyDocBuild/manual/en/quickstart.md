---
id: quickstart
title: Build and integrate
description: Install CySigyr and create a minimal reflected object.
section: Guide
parent: overview
order: 10
revision: 2
previous: overview
next: architecture
---

## Prepare dependencies {#requirements}

Use a C++20 compiler, CMake 3.24+, Python 3.10+ and an installed [CySokl](https://github.com/MrMybal/CySokl) package. Ninja is recommended. Under Windows, the build helper discovers Visual Studio's C++ tools. A library build does not require Node.js.

## Build and install {#build}

From the CySigyr source directory, with CySokl installed in the neighboring checkout:

```sh
python scripts/build.py --config Release --cysokl-prefix ../CySokl/build/install --install-prefix build/install
```

The helper configures, builds, runs enabled tests and installs headers, libraries, CMake exports and documentation. Replace the prefix argument for a different CySokl installation. `CYSOKL_PREFIX` overrides the helper's default sibling path. Use `--shared` for shared libraries and `--examples` to build the included examples.

Direct CMake commands offer the same installation workflow:

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=../CySokl/build/install
cmake --build build/release --config Release --parallel
cmake --install build/release --config Release --prefix build/install
```

## Link a consumer {#consumer}

Point the consumer's `CMAKE_PREFIX_PATH` at both installed package prefixes. Its CMake project can then use:

```cmake
find_package(CySigyr 0.1 CONFIG REQUIRED)
add_executable(MyApplication main.cpp)
target_link_libraries(MyApplication PRIVATE CySigyr::CySigyr)
```

The exported target propagates C++20 and the selected metadata flags. See [linking modes](doc:architecture#linking) when using multiple DLLs.

## Reflect a field {#first-type}

Save this as `main.cpp` in that consumer:

```cpp
#include <cysigyr/CySigyr.h>
#include <cysigyr/Macros.h>

struct Health { float hp = 100.0f; };

CYSIGYR_REFLECT(Health, "game.Health") {
    type.field<&Health::hp>("hp", 1);
}

int main() {
    cysigyr::GlobalRegistryScope scope; // the program owns the global registry
    Health health;
    auto& registry = cysigyr::TypeRegistry::global();
    auto result = registry.getField(cysigyr::AnyView::from(health), "hp");
    if (!result.ok()) return 1;
    return result.value().tryGet<float>().value_or(0.0f) == 100.0f ? 0 : 2;
}
```

The program exits successfully when the reflected field contains `100.0f`. Keep the object alive while a view refers to it, and inspect result statuses before reading their values. Continue with [reflection declarations](doc:reflection).
