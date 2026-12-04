---
id: quickstart
title: Compiler et intégrer
description: Installer CySigyr et créer un objet réfléchi minimal.
section: Guide
parent: overview
order: 10
sourceRevision: 2
previous: overview
next: architecture
---

## Préparer les dépendances {#requirements}

Utilisez un compilateur C++20, CMake 3.24+, Python 3.10+ et un paquet [CySokl](https://github.com/MrMybal/CySokl) installé. Ninja est recommandé. Sous Windows, le script détecte les outils C++ de Visual Studio. Compiler la bibliothèque ne nécessite pas Node.js.

## Compiler et installer {#build}

Depuis les sources de CySigyr, avec CySokl installé dans le projet voisin :

```sh
python scripts/build.py --config Release --cysokl-prefix ../CySokl/build/install --install-prefix build/install
```

Le script configure, compile, exécute les tests activés et installe les en-têtes, bibliothèques, exports CMake et documents. Adaptez l’argument de préfixe pour une autre installation de CySokl. `CYSOKL_PREFIX` remplace le chemin voisin utilisé par défaut. Ajoutez `--shared` pour les bibliothèques partagées et `--examples` pour compiler les exemples fournis.

Les commandes CMake directes proposent le même parcours d’installation :

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=../CySokl/build/install
cmake --build build/release --config Release --parallel
cmake --install build/release --config Release --prefix build/install
```

## Lier un consommateur {#consumer}

Ajoutez les deux préfixes d’installation à `CMAKE_PREFIX_PATH` dans le projet consommateur. Son projet CMake peut alors utiliser :

```cmake
find_package(CySigyr 0.1 CONFIG REQUIRED)
add_executable(MyApplication main.cpp)
target_link_libraries(MyApplication PRIVATE CySigyr::CySigyr)
```

La cible exportée propage C++20 et les options de métadonnées sélectionnées. Consultez les [modes de liaison](doc:architecture#linking) pour une application répartie entre plusieurs DLL.

## Réfléchir un champ {#first-type}

Enregistrez ce fichier sous `main.cpp` dans le consommateur :

```cpp
#include <cysigyr/CySigyr.h>
#include <cysigyr/Macros.h>

struct Health { float hp = 100.0f; };

CYSIGYR_REFLECT(Health, "game.Health") {
    type.field<&Health::hp>("hp", 1);
}

int main() {
    cysigyr::GlobalRegistryScope scope; // le programme possède le registre global
    Health health;
    auto& registry = cysigyr::TypeRegistry::global();
    auto result = registry.getField(cysigyr::AnyView::from(health), "hp");
    if (!result.ok()) return 1;
    return result.value().tryGet<float>().value_or(0.0f) == 100.0f ? 0 : 2;
}
```

Le programme se termine avec succès si le champ réfléchi contient `100.0f`. Gardez l’objet vivant tant qu’une vue le désigne et examinez les statuts avant de lire les valeurs des résultats. Poursuivez avec les [déclarations de réflexion](doc:reflection).
