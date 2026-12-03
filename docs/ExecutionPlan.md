# CySigyr — Plan d'Architecture & Spécification Complète

> **Document de référence & brief d'implémentation** destiné à guider le développement complet de **CySigyr** (Librairie Standalone de **Réflexion C++20 Unifiée** & **Contrat d'Extension Scripting** de **Cyngine**), **100 % indépendante de tout langage de script** *(zéro Luau, zéro C#, zéro AngelScript, zéro WASM dedans)* et **totalement désactivable à la compilation (`CYSIGYR_ENABLED=0`)**.

---

## 1. Vision & Positionnement dans l'écosystème Cyngine

**CySigyr** est la couche de **métadonnées runtime et de contrat d'invocation** qui permet d'exposer **une seule fois** les types, champs, méthodes, énums et signaux C++20 afin de connecter ultérieurement n'importe quel consommateur sans dupliquer les bindings :

```text
  Code C++20 (Moteur / Jeu / Plugins)
  └── 1 seule déclaration CYSIGYR_REFLECT(...)  [disparaît totalement si CYSIGYR_ENABLED=0 !]
                  │
              CySigyr  (TypeRegistry + Variant + MethodThunk + Signal + IScriptRuntime + C ABI)
             /    |    \        \           \
     (futur)   (futur)  (futur)  CyngineEditor  CyKive / CyNodyr / CyMCPSDK
   Plugin Luau  C#/AS   Nodal    (Inspecteur)   (Sérialisation / RPC / IA)
```

* **Aucun langage de script embarqué** : `CySigyr` ne contient ni Luau, ni C#, ni AngelScript, ni WASM, ni éditeur nodal. Ces langages seront des **modules/plugins séparés** qui s'appuieront sur `CySigyr::ScriptContract` et `CySigyr::Core` (ou `CySigyr::CAbi`).
* **Compile-Out Total & Granulaire *(inspiré de `CyInsightLib`)*** :
  * **`CYSIGYR_ENABLED=0`** : un jeu écrit 100 % en C++ sans réflexion ni scripting ne lie que **`CySigyr::Headers`** → toutes les macros `CYSIGYR_*` disparaissent à la compilation (**0 octet de métadonnées, 0 table statique, 0 cycle CPU, 0 binaire runtime linké** !).
  * **Stripping granulaire** selon le profil de build (`CyngineBuild`) :
    * `CYSIGYR_WITH_EDITOR_META=0/1` *(strippe tooltips, catégories, noms d'affichage, ranges UI en Shipping)*
    * `CYSIGYR_WITH_SCRIPT_BINDINGS=0/1` *(strippe les thunks `MethodMeta`, `SignalMeta` et `IScriptRuntime` si le jeu est 100 % C++ pur sans scripting !)*
    * `CYSIGYR_WITH_SERIALIZATION_META=0/1` *(garde uniquement `FieldId` / versions / flags `Replicated` pour `CyKive`/`CyNodyr` si voulu)*

---

## 2. Standards d'ingénierie (alignés sur `CyDSP`, `CySokl` & `CyInsightLib`)

* **Langage & Build** : CMake **3.24+**, **C++20**, exporté via `find_package(CySigyr CONFIG REQUIRED)`.
* **Dépendance minimale** : **`CySokl::CySokl`** (`../CySokl/build/install`) pour macros, `Name`, `Uuid`, `Status`/`Result<T>`, `SmallVector`, `Hash` XXH64. *(Optionnels `OFF` par défaut : `CYSIGYR_WITH_CYSKALYR` pour enregistrement natif des types maths `Vec3/DVec3/Quat/Rotator/Transform`, et `CYSIGYR_WITH_CYKIVE` pour pont schéma `CyKive`.)*
* **Zéro dépendance tierce externe**, zéro téléchargement réseau au configure CMake.
* **Hot-Reload DLL/SO Safe** : un seul `TypeRegistry` partagé par processus (support build statique **ou** partagé `BUILD_SHARED_LIBS` pour les architectures modulaires `CyngineCore`), avec enregistrement scopé par **`ModuleId`** permettant un `unregisterModule(moduleId)` propre sans jamais laisser de pointeur vers une DLL déchargée !
* **Zéro allocation sur les appels chauds (`invoke` / `getField` / `setField`)** : `Variant` à Small Buffer Optimization (32 octets) + `AnyView` / `AnyMutView` sans copie.
* **Plateformes cibles** : Windows x64 (`clang-cl` & MSVC), Linux x64, macOS (ARM64/x64), Android ARM64.
* **Validation opt-in** : `CYSIGYR_BUILD_TESTS`, `CYSIGYR_BUILD_MEASUREMENTS`, `CYSIGYR_SANITIZE_ADDRESS` (OFF par défaut).
* **Licence** : MIT, Copyright © 2026 MrMybal CyberAlien.

---

## 3. Architecture des Cibles CMake & Arborescence

### 3.1 Cibles exportées
| Cible CMake | Rôle | Dépendances |
| --- | --- | --- |
| `CySigyr::Headers` *(INTERFACE)* | Macros de déclaration compile-out (`CYSIGYR_ENABLED=0/1`, `CYSIGYR_WITH_*`), types d'attributs & no-op stubs. **Suffisant seul quand `CYSIGYR_ENABLED=0` (0 binaire linké) !** | `CySokl::CySokl` |
| `CySigyr::Core` | `TypeRegistry` thread-safe avec `ModuleId` (Hot-Reload safe), `Variant` (SBO 32B), `AnyView`/`AnyMutView`, `TypeMeta`, `FieldMeta`, `MethodMeta`, `SignalMeta`, `EnumMeta`, `AttributeSet`, `SchemaExporter` (JSON `.cysigyr.json`). | `CySigyr::Headers` |
| `CySigyr::ScriptContract` | Interface `IScriptRuntime`, `ScriptModuleHandle`, `ScriptHost`, `ScriptExecutionLimits` (quotas CPU/RAM), `ScriptDiagnostic`, `ScriptDebugHook` (breakpoints / stepping pour futurs plugins Luau, C#, AngelScript, WASM, Nodal). | `CySigyr::Core` |
| `CySigyr::CAbi` *(opt-in, ON par défaut)* | ABI C pure stable (`cysigyr_c.h`) exposant `TypeRegistry`, lecture/écriture de champs, invocation de méthodes et abonnement signaux pour bindings externes (C#, Rust, Zig, Python, WASM). | `CySigyr::Core` |
| `CySigyr::CySigyr` | Cible complète (`Core` + `ScriptContract` + `CAbi`). | — |

### 3.2 Arborescence du dépôt (`CySigyr/`)
```text
CySigyr/
├── CMakeLists.txt
├── CMakePresets.json
├── LICENSE
├── README.md
├── README.fr.md
├── VERSION.md
├── .clang-format
├── .gitignore
├── cmake/
│   ├── CySigyrConfig.cmake.in
│   └── toolchains/
├── docs/
│   ├── Architecture.md
│   ├── CompileOutAndStripping.md      # CYSIGYR_ENABLED=0, stripping Editor/Script/Serialization
│   ├── ReflectionApiGuide.md          # Types, Champs, Méthodes, Signaux, Enums, Héritage, Hot-Reload
│   ├── ScriptRuntimeContract.md       # Comment écrire un futur plugin Luau / C# / AngelScript / Nodal
│   ├── CAbiAndSchemaExport.md         # cysigyr_c.h & .cysigyr.json pour génération de stubs .d.luau/.cs
│   ├── ConsumerHandoff.md             # Contrat prêt pour CyngineCore, CyngineEditor, CyngineBuild
│   └── Validation.md
├── include/
│   └── cysigyr/
│       ├── CySigyr.h                  # Umbrella header
│       ├── Macros.h                   # CYSIGYR_ENABLED, CYSIGYR_WITH_*, CYSIGYR_REFLECT (no-op si OFF!)
│       ├── core/
│       │   ├── Attributes.h           # FieldFlags (EditAnywhere, ScriptReadWrite, Replicated...), MethodFlags, Ranges
│       │   ├── AnyView.h              # AnyView / AnyMutView (référence typée non-owning 0 copie)
│       │   ├── Types.h                # TypeId (XXH64 nom canonique stable!), ModuleId, FieldId, MethodId, SignalId
│       │   ├── Variant.h              # Variant SBO 32B zéro-alloc pour primitifs, Name, Uuid, Vec/Quat, Handles
│       │   └── Version.h
│       ├── reflect/
│       │   ├── EnumMeta.h             # EnumMeta (valeurs, noms, bitflags, toString/fromString)
│       │   ├── FieldMeta.h            # Offset, FieldId, getter/setter, defaultValue, TypeId, Attributes
│       │   ├── MethodMeta.h           # Signature, noms & défauts des paramètres, fast thunk invoke(), flags
│       │   ├── SignalMeta.h           # Connexion/déconnexion C++ & scripts, emission typée
│       │   ├── TypeMeta.h             # Struct/Class, taille/align, parents, factory create/destroy, champs/méthodes/signaux
│       │   ├── TypeBuilder.h          # DSL C++20 fluide (type.field<...>().method<...>().signal<...>())
│       │   └── TypeRegistry.h         # Registre global par processus + ModuleRegistrationScope (Hot-Reload DLL safe)
│       ├── schema/
│       │   └── SchemaExporter.h       # Export JSON déterministe (.cysigyr.json) + diff de schéma
│       ├── script/
│       │   ├── ScriptLimits.h         # Quotas sandbox (maxInstructions, maxMemoryBytes, maxCallDepth)
│       │   ├── ScriptDebug.h          # IScriptDebugHook (breakpoints par source/nodeId, callstack)
│       │   ├── ScriptRuntime.h        # Interface IScriptRuntime (load, unload, hotReload, tick, invoke)
│       │   └── ScriptHost.h           # Gestionnaire multi-runtimes simultané (ex. Luau + C# + Nodal ensemble!)
│       └── c_api/
│           └── cysigyr_c.h            # ABI C pure stable
├── src/
│   ├── core/
│   ├── reflect/
│   ├── schema/
│   ├── script/
│   └── c_api/
├── examples/
│   ├── BasicReflectionAndInvoke.cpp
│   ├── CompileOutZeroOverheadDemo.cpp
│   ├── HotReloadModuleScopeDemo.cpp
│   └── MockScriptRuntimePlugin.cpp
├── tests/
│   ├── Contracts.cpp                  # TypeId stable (jamais typeid.name), Variant SBO 32B, flags, ABI
│   ├── ReflectionRegression.cpp       # Types, héritage, enums, champs, méthodes, signaux, factory, ASan
│   ├── HotReloadModuleRegression.cpp  # Register -> use -> unregisterModule -> re-register (0 dangling ptr!)
│   ├── ScriptContractRegression.cpp   # Multi-runtime ScriptHost avec 2 runtimes mock simultanés + debug hooks
│   ├── SchemaAndCAbiRegression.cpp    # Export .cysigyr.json déterministe + tests C99/C11 purs sur cysigyr_c.h
│   ├── CompileOutOffTest.cpp          # Compilé en cible séparée avec CYSIGYR_ENABLED=0 + CySigyr::Headers SEUL!
│   ├── StrippedModesTest.cpp          # Compilé avec CYSIGYR_WITH_EDITOR_META=0 & CYSIGYR_WITH_SCRIPT_BINDINGS=0!
│   └── Measurements.cpp               # Coût ns d'un invoke() / getField() / signal emit + 0 alloc vérifié
├── scripts/
│   ├── build.py
│   ├── validate.py
│   └── build_android.py
└── third_party/
    └── manifest.json                  # Vide (zéro dépendance externe)
```

---

## 4. Spécifications Techniques Clés

### 4.1 Compile-Out Total & Stripping Granulaire (`Macros.h`)
Le code utilisateur écrit une seule fois :
```cpp
#include <cysigyr/Macros.h>

struct HealthComponent {
    float hp = 100.0f;
    void takeDamage(float amount) { hp -= amount; }
};

CYSIGYR_REFLECT(HealthComponent, "game.HealthComponent") {
    type.field<&HealthComponent::hp>("hp", 1)
        .editor(CYSIGYR_EDITOR_META("Health", "Current HP", 0.0f, 100.0f))
        .flags(FieldFlags::EditAnywhere | FieldFlags::ScriptReadWrite | FieldFlags::Replicated);
    type.method<&HealthComponent::takeDamage>("takeDamage", { "amount" })
        .flags(MethodFlags::ScriptCallable | MethodFlags::ServerRpc);
}
```
* **Quand `CYSIGYR_ENABLED=0`** : `CYSIGYR_REFLECT(...)` ne génère **aucune fonction, aucun enregistrement, aucune chaîne de caractères littérale, aucun appel au `TypeRegistry`** — le fichier `.cpp` compile proprement avec `CySigyr::Headers` seul, **sans linker `CySigyr::Core`** !
* **Quand `CYSIGYR_WITH_EDITOR_META=0`** : `CYSIGYR_EDITOR_META(...)` se compile en tag vide → zéro chaîne de tooltip/catégorie dans le binaire Shipping !
* **Quand `CYSIGYR_WITH_SCRIPT_BINDINGS=0`** : `type.method<...>()` et `type.signal<...>()` deviennent des no-op `constexpr` (aucun thunk de méthode n'est instancié ni compilé — gain massif de temps de compilation et de taille binaire sur un jeu 100 % C++ !).

### 4.2 `TypeId` Stables, `Variant` Zéro-Alloc & Hot-Reload Safe
* **`TypeId`** = hash XXH64 (`CySokl`) du nom canonique explicite (`"game.HealthComponent"`) — **jamais `typeid(T).name()`**, donc 100 % identique entre Windows/Linux/macOS/Android et entre DLLs !
* **`Variant` (32 octets SBO)** : stocke sans aucune allocation heap : `void/monostate`, `bool`, `i8..i64`, `u8..u64`, `f32`, `f64`, `cysokl::Name`, `cysokl::Uuid`, `EntityHandle/u64`, pointeur typé `(TypeId, void*)`, et petits vecteurs/quaternions jusqu'à 24 octets *(ou `DVec3` 24B !)*.
* **`ModuleRegistrationScope`** : chaque module/DLL enregistre ses types via son `ModuleId`. Lors d'un Hot-Reload dans `CyngineCore`, `registry.unregisterModule(moduleId)` purge atomiquement les `TypeMeta`/`MethodMeta`/`SignalMeta` obsolètes et notifie `ScriptHost::onModuleUnregistered(moduleId)` afin que les futurs runtimes (Luau/C#/Nodal) invalident proprement leurs caches.

### 4.3 Contrat Multi-Langages (`ScriptHost` + `IScriptRuntime`)
* `ScriptHost` peut héberger **plusieurs `IScriptRuntime` simultanément** (ex. un plugin Luau pour les mods + un plugin C# ou Nodal pour le gameplay), identifiés par `runtimeName` (`"luau"`, `"csharp"`, `"angelscript"`, `"wasm"`, `"nodal"`).
* Expose le cycle de vie uniforme : `initialize(TypeRegistry&)`, `loadScript(virtualPath, sourceOrBytecode)`, `hotReloadScript(...)`, `unloadScript(...)`, `tick(dt)`, `invokeExport(...)`, `setLimits(ScriptLimits)`, `setDebugHook(IScriptDebugHook*)`.
* **`SchemaExporter`** : dump complet du `TypeRegistry` en `.cysigyr.json` déterministe → point d'entrée unique pour que les futurs plugins génèrent automatiquement leurs fichiers d'autocomplétion (`.d.luau`, `.cs`, catalogue de nœuds Nodal, docs).

---

## 5. Feuille de Route par Jalons (Exécution Séquentielle)

### Jalon 0 — Socle Projet, Liaison `CySokl`, Macros Compile-Out, `Variant` & `AnyView`
* [ ] Initialiser le dépôt (`LICENSE` MIT © 2026 MrMybal CyberAlien, `CMakeLists.txt`, `CMakePresets.json`, export `CySigyrConfig.cmake`).
* [ ] Brancher `CySokl::CySokl` (`../CySokl/build/install`) + option `CYSIGYR_WITH_CYSKALYR=OFF`.
* [ ] Implémenter `Macros.h` (flags `CYSIGYR_ENABLED`, `CYSIGYR_WITH_EDITOR_META`, `CYSIGYR_WITH_SCRIPT_BINDINGS`, `CYSIGYR_WITH_SERIALIZATION_META`), `core/` (`Types.h`, `Attributes.h`, `AnyView.h`, `Variant.h`).
* **Validation** : `Contracts.cpp` (`sizeof(Variant) <= 32`, 0 alloc sur primitifs/Name/Uuid/DVec3, stabilité `TypeId`).

### Jalon 1 — Moteur de Réflexion Complet (`TypeRegistry`, Champs, Méthodes, Signaux, Enums, Hot-Reload)
* [ ] Implémenter `reflect/` (`EnumMeta`, `FieldMeta`, `MethodMeta` + thunks rapides, `SignalMeta`, `TypeMeta`, `TypeBuilder`, `TypeRegistry` avec `ModuleRegistrationScope`).
* **Validation** : `ReflectionRegression.cpp` (héritage, enums/bitflags, lecture/écriture champs, invocation méthodes avec défauts, signaux connect/emit/disconnect) + `HotReloadModuleRegression.cpp` (register → unregisterModule → re-register sous ASan/UBSan).

### Jalon 2 — Preuve Compile-Out (`OFF` & Stripped Modes), Export Schéma JSON & C ABI
* [ ] Implémenter `schema/SchemaExporter.h` (`.cysigyr.json` déterministe + diff de schéma) et `c_api/cysigyr_c.h` (`CySigyr::CAbi`).
* [ ] Écrire et brancher les 2 cibles de test compile-out :
  * `CompileOutOffTest.cpp` (compilé avec **`CYSIGYR_ENABLED=0` et lié UNIQUEMENT à `CySigyr::Headers`** — preuve qu'aucun symbole runtime n'est référencé !)
  * `StrippedModesTest.cpp` (compilé avec `CYSIGYR_WITH_EDITOR_META=0` et `CYSIGYR_WITH_SCRIPT_BINDINGS=0` — prouve que tooltips et thunks de méthodes sont bien absents !).
* **Validation** : `SchemaAndCAbiRegression.cpp` (test pur C99/C11 sur `cysigyr_c.h`) + `CompileOutOffTest` + `StrippedModesTest`.

### Jalon 3 — Contrat Multi-Runtimes (`CySigyr::ScriptContract`), Benchmarks & Handoff **Cyngine**
* [ ] Implémenter `script/` (`ScriptLimits`, `ScriptDebug`, `ScriptRuntime`, `ScriptHost`).
* [ ] Implémenter `ScriptContractRegression.cpp` (2 runtimes mock enregistrés simultanément sur `ScriptHost`, invoquant de vraies méthodes/signaux C++ via `TypeRegistry`, test de `onModuleUnregistered` Hot-Reload).
* [ ] Implémenter `tests/Measurements.cpp` (latence en ns d'un `getField`/`setField`/`invoke`/`signal emit` + preuve **0 alloc**), `examples/`, `scripts/build.py`, `scripts/validate.py`, `scripts/build_android.py`, `docs/` et `docs/ConsumerHandoff.md`.
* [ ] Vérifier `cmake --install ... --prefix build/install` (statique **et** partagé pour le partage de registre entre DLLs).

---

## 6. Consignes Opérationnelles pour l'Agent d'Implémentation

1. **Zéro langage de script embarqué** : ne pas ajouter Luau, Lua, AngelScript, C# ou WASM dans `CySigyr`. Ceux-ci seront des plugins externes futurs s'appuyant sur `CySigyr::ScriptContract` / `CySigyr::CAbi`.
2. **Compile-out absolu obligatoire** : `CompileOutOffTest.cpp` doit véritablement compiler **sans linker `CySigyr::Core`** lorsque `CYSIGYR_ENABLED=0`, et prouver que le code utilisant `CYSIGYR_REFLECT(...)` reste 100 % valide et sans warnings.
3. **Jamais `typeid(T).name()`** : tous les `TypeId` reposent sur le hash XXH64 (`CySokl`) d'un nom canonique explicite.
4. **Avancer jalon par jalon** : compiler sans warnings critiques (`/W4` / `-Wall -Wextra`) et passer 100 % des tests du jalon `N` avant d'ouvrir le jalon `N+1`.
