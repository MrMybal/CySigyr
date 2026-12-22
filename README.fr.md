<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/fr/overview">Manuel</a><br>
      <a href="https://github.com/MrMybal/CySigyr">Dépôt</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle"><strong>CySigyr</strong></td>
    <td width="300" align="right" valign="top">
      <p><sub>Licence de la bibliothèque</sub><br><a href="LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.fr.md"><strong>0.3.0</strong></a><br><strong>EN DÉVELOPPEMENT</strong></p>
    </td>
  </tr>
</table>

<h1 align="center">CySigyr</h1>

Réflexion C++20 et contrat de scripting indépendant des langages pour les développeurs de moteurs, d’éditeurs et de plugins de l’écosystème Cyngine. Décrivez vos types C++ une fois, puis inspectez leurs champs, invoquez leurs méthodes, connectez leurs signaux et exportez leurs schémas avec les mêmes métadonnées.

> **EN DÉVELOPPEMENT · 0.3.0**
>
> Les sources comprennent des changements postérieurs à la version initiale. Consultez les [notes de version](VERSION.fr.md) et les [limites documentées](Documentation/Documentation.html#/fr/troubleshooting/limitations) avant l’intégration.

## À propos de CySigyr

CySigyr sépare la réflexion de l’exécution des langages. `TypeRegistry` fournit les métadonnées et les appels dynamiques ; les plugins externes implémentent `IScriptRuntime` et se rattachent à `ScriptHost`. Une interface C prend en charge les consommateurs qui ne peuvent pas lier l’API C++. Les moteurs de langages et les bindings générés sont des projets distincts.

Une application peut lier les cibles CMake séparément ou supprimer la réflexion à la compilation. CySigyr dépend de [CySokl](https://github.com/MrMybal/CySokl) et ne télécharge aucune dépendance pendant la configuration CMake.

## Fonctionnalités

- **Réflexion** : noms canoniques explicites, identifiants XXH64, champs, méthodes, énumérations, signaux et héritage non virtuel.
- **Valeurs** : `Variant` de 32 octets avec stockage interne, vues d’objets non propriétaires `AnyView` / `AnyMutView` et fonctions de première classe (`ScriptCallable`, `ScriptFunction<R(Args...)>`).
- **Cycle des modules** : enregistrements rattachés à un module, notifications de retrait et accès partagé aux métadonnées pour gérer les caches.
- **Contrat de scripting** : plusieurs runtimes externes, contextes d’exécution aux limites propres, interfaces de débogage bloquante et asynchrone (style DAP), attributs destinés aux scripts.
- **Interopérabilité** : en-tête compatible C99/C11, schémas JSON déterministes et comparaison de schémas.
- **Profils de compilation** : suppression complète de la réflexion ou retrait sélectif des métadonnées d’éditeur, de scripting et de sérialisation.
- **Traçage (facultatif)** : `CYSIGYR_TRACE` enregistre les enregistrements, exports de schémas, appels de scripts et arrêts du débogueur avec le runtime partagé [CyInsightLib](https://github.com/MrMybal/CyInsightLib) de l’application ; désactivé par défaut, aucun SDK n’est alors nécessaire.

---

## Installation

Compilez depuis les sources avec un compilateur C++20, CMake 3.24+, Python 3.10+ et un paquet CySokl installé. Ninja est recommandé. Les scripts du projet couvrent Windows (MSVC, clang-cl, Clang 23), Linux (GCC, Clang 23) et Android arm64-v8a (NDK, compilation seule) ; les autres cibles demandent leur propre validation.

Installez la bibliothèque avec les commandes suivantes, puis utilisez `find_package(CySigyr CONFIG REQUIRED)`. Pour lire le manuel bilingue, ouvrez `Documentation/Documentation.html` depuis votre copie locale ou l’archive des sources téléchargée. GitHub affiche le code HTML au lieu d’exécuter ce lecteur.

## Sources, compilation et bibliothèques nécessaires

```sh
git clone https://github.com/MrMybal/CySigyr.git
cd CySigyr
python scripts/build.py --config Release --install-prefix build/mon-prefixe
```

Le script configure, compile, exécute les tests activés et installe le paquet. Il détecte Visual Studio sous Windows. CySokl, CySkalyr et CyKive viennent des préfixes officiels de leurs dépôts voisins (`../CySokl/build/install`, `install-shared` avec `--shared`, `install-linux[-shared]` sous Linux ; `python scripts/prefixes.py` les liste) ; chacun doit annoncer la version de son dépôt, aucune version n’est épinglée. `--deps` les compile plutôt depuis leur dernier commit (`scripts/deps.py`, dans `build/deps`) ; `--cysokl-prefix` ou `CYSOKL_PREFIX` désigne une autre installation. Les préfixes officiels de CySigyr (`build/install`, `install-shared`, `install-linux`, `install-linux-shared`, `install-android-arm64-v8a`) sont publiés par `python scripts/install_prefixes.py`, qui compile, teste et vérifie chaque paquet avec `tests/consumer` avant de le copier sur le préfixe. `python scripts/validate_cyngine.py [--wsl]` construit et teste dans les conditions de Cyngine (Clang 23, quatre paliers) ; voir [docs/BuildManifest.md](docs/BuildManifest.md).

```cmake
find_package(CySigyr 0.3 CONFIG REQUIRED)
target_link_libraries(MyApplication PRIVATE CySigyr::CySigyr)
```

| Cible | Rôle |
| --- | --- |
| `CySigyr::Headers` | En-têtes et déclarations neutralisées ; suffit avec `CYSIGYR_ENABLED=0` |
| `CySigyr::Core` | Registre de réflexion, valeurs et export de schémas |
| `CySigyr::ScriptContract` | Contrats de runtimes externes et de débogage, avec `ScriptHost` |
| `CySigyr::CAbi` | Interface C pure |
| `CySigyr::CySigyr` | Cible globale, réduite à Headers lorsque la réflexion est désactivée |

Le programme possède le registre global : rien n’est enregistré avant `main` et rien ne reste alloué après la destruction du registre. Installez-en un au début de `main` (`cysigyr::GlobalRegistryScope registry;`), ou créez un `TypeRegistry`, passez-le à `TypeRegistry::installGlobal` et appelez `registerStaticDeclarations()`.

Utilisez `--shared` pour produire les bibliothèques partagées. Les plugins qui partagent le registre global entre DLL doivent tous lier les mêmes bibliothèques partagées CySigyr. Consultez le [guide d’intégration](Documentation/Documentation.html#/fr/architecture/linking) et les [profils de compilation](Documentation/Documentation.html#/fr/profiles).

---

## Licence

CySigyr utilise la [licence MIT](LICENSE), copyright © 2026 MrMybal CyberAlien.

| Bibliothèque · sources | Licence · texte | Utilisation / périmètre |
| --- | --- | --- |
| [CySokl](https://github.com/MrMybal/CySokl) | [MIT](https://github.com/MrMybal/CySokl/blob/main/LICENSE) | Bibliothèque de base C++ obligatoire |
| [CySkalyr](https://github.com/MrMybal/CySkalyr) | [MIT](https://github.com/MrMybal/CySkalyr/blob/main/LICENSE) | Recherche de paquet CMake optionnelle, désactivée par défaut |
| [CyKive](https://github.com/MrMybal/CyKive) | [MIT](https://github.com/MrMybal/CyKive/blob/main/LICENSE) | Recherche de paquet CMake optionnelle, désactivée par défaut |
| [CyInsightLib](https://github.com/MrMybal/CyInsightLib) | [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE) | Runtime de trace partagé optionnel (`CYSIGYR_TRACE`), désactivé par défaut |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT et notices du lecteur](Documentation/DocData/THIRD_PARTY_NOTICES.txt) | Génération documentaire et lecteur distribué ; aucune dépendance du runtime C++ |

Conservez les licences et notices complètes fournies avec chaque composant. Ce tableau en indique le périmètre.

## Références et liens

- [Manuel anglais](Documentation/Documentation.html#/en/overview) · [Manuel français](Documentation/Documentation.html#/fr/overview)
- [Exemple de réflexion C++](examples/BasicReflectionAndInvoke.cpp)
- [Exemple de runtime externe](examples/MockScriptRuntimePlugin.cpp)
- [Contrat d’intégration](docs/ConsumerHandoff.md)
- [Notes de version](VERSION.fr.md) · [Suivi des problèmes](https://github.com/MrMybal/CySigyr/issues)

<details>
<summary><strong>AI Usage</strong></summary>

- [Guide documentaire séparé](Documentation/DocAI.md) — points d’entrée et contrat de rédaction.
- [Intégration de la bibliothèque](docs/ConsumerHandoff.md) — cibles CMake, cycle des modules et contrats des consommateurs.

</details>
