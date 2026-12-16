---
id: tracing
title: Déboguer avec CyInsightLib
description: Capturer enregistrements, appels de scripts et arrêts du débogueur avec le runtime de trace partagé de l’application.
section: Intégration
parent: architecture
order: 75
sourceRevision: 2
---

## Activer le traçage {#enable}

Le traçage est facultatif et désactivé par défaut. Une compilation normale ne demande que CySokl : elle ne recherche ni ne télécharge CyInsightLib. Pour compiler un CySigyr instrumenté :

```sh
python scripts/build.py --trace --examples --build-dir build/trace
```

La compilation utilise une cible `CyInsightLib::CyInsightLib` fournie par le projet parent, sinon un paquet partagé CyInsightLib 0.1.1, sinon elle récupère `v0.1.1` (commit `bc844721`) de son dépôt. Hors ligne, passez `--cyinsight-prefix <préfixe installé> --no-trace-fetch`, ou `--cyinsight-source <copie de v0.1.1>`. Ajoutez `--shared` pour la variante DLL / objet partagé.

| Option CMake | Défaut | Effet |
| --- | --- | --- |
| `CYSIGYR_TRACE` | `OFF` | Instrumente les sources compilées de `CySigyr::Core` et `CySigyr::ScriptContract`. |
| `CYSIGYR_TRACE_FETCH` | `ON` | Autorise la récupération des sources quand le traçage est actif et qu’aucune cible ni aucun paquet n’existe. |

Avec `CYSIGYR_ENABLED=OFF`, rien n’est compilé, donc rien à instrumenter : `CYSIGYR_TRACE` est ignorée et aucun SDK n’est nécessaire. La macro `CYSIGYR_TRACE_ENABLED`, exportée par `CySigyr::Headers`, et la variable de paquet `CySigyr_TRACE_ENABLED` indiquent comment la bibliothèque a été compilée. Changer la macro chez un consommateur n’instrumente pas une bibliothèque déjà compilée.

## Partager le runtime de l’application {#runtime}

Toutes les bibliothèques, DLL et plugins instrumentés d’un processus doivent utiliser un seul runtime partagé `CyInsightLib::CyInsightLib` : un runtime statique est refusé. Seuls les fichiers `.cpp` sont instrumentés et les en-têtes publics n’incluent jamais le SDK : le lien est privé, et consommateurs instrumentés ou non partagent la même ABI.

Pour des paquets installés, mettez le préfixe de CySigyr et celui du runtime dans `CMAKE_PREFIX_PATH`. Un paquet CySigyr instrumenté trouve le runtime de lui-même si le parent ne l’a pas fourni :

```cmake
find_package(CySigyr 0.2 CONFIG REQUIRED)
find_package(CyInsightLib 0.1.1 CONFIG REQUIRED)
target_link_libraries(app PRIVATE CySigyr::CySigyr CyInsightLib::CyInsightLib)
```

Déployez la DLL ou l’objet partagé du runtime à côté de l’application. Un runtime récupéré par CySigyr est installé avec CySigyr quand `CYSIGYR_INSTALL` est active ; celui fourni par le parent reste à la charge du parent. Conservez sa notice MIT dans votre distribution.

Un moteur qui compile lui-même les sources de CySigyr (voir `docs/BuildManifest.md`) leur donne la définition `CYSIGYR_TRACE_ENABLED=1` et lie le runtime partagé. Sans cette définition, les sources suivent `CYINSIGHTLIB_ENABLED` quand la construction la définit (comme CySokl), et sont compilées sans traçage sinon.

## Démarrer une capture {#session}

CySigyr ne fait qu’émettre des événements : il ne crée jamais de session. L’application possède la session, le fichier et le rythme de collecte :

```cpp
#include <CyInsightLib/CyInsight.hpp>

cyi::Session session;
cyi::Config config;
config.file = "application.cytrace";   // vide : collecte en direct seulement
config.background_thread = false;       // appeler alors session.Pump()
std::string error;
const bool tracing = session.Start(config, error);
```

Nommez vos threads avec `CYI_THREAD_NAME` et placez les appels à CySigyr dans vos propres frames (`CYI_FRAME_BEGIN` / `CYI_FRAME_END`) et scopes. En collecte manuelle, appelez `session.Pump()` et `session.Read()` hors du travail mesuré. Terminez tous les threads producteurs et fermez tous les scopes avant `session.Stop()` et avant de décharger un module instrumenté. CySigyr fonctionne de la même façon sans session ou après un démarrage échoué.

L’exemple exécutable est `examples/CyInsightCapture.cpp`. Compilé avec `--trace --examples`, lancez `cysigyr_example_CyInsightCapture` depuis le répertoire de compilation ; son premier argument facultatif est le chemin de sortie (par défaut `cysigyr.cytrace`). Il relit sa capture avec `CyInsightLib::Trace` et échoue s’il manque un scope attendu. Compilé sans traçage, il fait le même travail sans SDK.

## Lire les mesures {#events}

Les scopes couvrent les opérations de mise en place et les frontières avec les scripts, jamais la réflexion champ par champ ou appel par appel :

| Domaine | Scopes |
| --- | --- |
| Registre | `CySigyr/Registry/RegisterStaticDeclarations`, `RegisterType`, `RegisterEnum`, `UnregisterModule`, `Clear` |
| Schéma | `CySigyr/Schema/ExportJson`, `ComputeHash`, `CaptureSnapshot`, `Diff` |
| Hôte de scripts | `CySigyr/Script/Initialize`, `Shutdown`, `RegisterRuntime`, `UnregisterRuntime`, `LoadScript`, `HotReloadScript`, `UnloadScript`, `Tick`, `ModuleUnregistered` |
| Par runtime | `CySigyr/Script/<runtime>/InvokeExport`, `CySigyr/Script/<runtime>/Tick` |
| Débogueur | `CySigyr/Debug/Parked` : le temps qu’un thread de script est resté arrêté dans `ScriptDebugGate::park`, tâches d’inspection comprises |

Les scopes par runtime utilisent des sites créés à l’enregistrement du runtime (catégorie `CySigyr`). Un runtime réenregistré sous le même nom, après le rechargement d’un plugin, retrouve les mêmes sites : ses lignes restent continues. `CySigyr/Script/Tick` contient un `<runtime>/Tick` par runtime.

Deux valeurs échantillonnées : `CySigyr/Registry/Types` (types du dernier registre modifié) et `CySigyr/Script/Runtimes` (runtimes du dernier hôte modifié). Un échec d’enregistrement statique est aussi journalisé en avertissement dans la catégorie `CySigyr/Registry`.

Désactivée, l’instrumentation n’évalue aucun argument et n’a besoin d’aucun en-tête du SDK. Activée, elle ajoute un coût de mesure aux frontières ci-dessus et aucune allocation à `invokeExport`.

## Instrumenter un runtime de scripts {#runtime-sites}

Le runtime du langage connaît les fonctions de script, pas CySigyr. Avec CyInsightLib 0.1.1, un runtime crée un site par fonction de script à la compilation d’un module, puis ouvre un scope explicite autour de chaque appel :

```cpp
// À la compilation (cyi::MakeSite verrouille : jamais à chaque appel).
function.site = cyi::MakeSite(function.name, request.virtualPath, function.line, "MyScript");

// À chaque appel : imbriqué dans CySigyr/Script/<runtime>/InvokeExport.
const cyi::ScopeToken token = cyi::ScopeBegin(function.site);
// ... exécuter la fonction ...
cyi::ScopeEnd(token);
```

Même nom, même fichier et même ligne donnent le même site : un rechargement à chaud conserve les lignes des fonctions inchangées. Un runtime à coroutines peut donner à chacune une piste logique (`cyi::TrackCreate`, `TrackEnter`, `TrackLeave`) pour qu’un scope suspendu sur un thread et repris sur un autre reste un seul scope. Le [contrat d’intégration](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.md) du SDK détaille les règles de propriété et de durée de vie.

Ouvrez le `.cytrace` terminé avec une version de CyInsights qui prend en charge le format 1.1, ou lisez-le avec `CyInsightLib::Trace`.
