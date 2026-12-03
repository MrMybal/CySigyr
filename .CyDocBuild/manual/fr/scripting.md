---
id: scripting
title: Runtimes de scripting externes
description: Implémenter IScriptRuntime, router les scripts et appliquer les limites d’exécution.
section: API publique
parent: architecture
order: 50
sourceRevision: 1
---

## Implémenter le contrat de runtime {#contract}

Liez `CySigyr::ScriptContract` et implémentez `cysigyr::IScriptRuntime`, déclaré dans `<cysigyr/script/ScriptRuntime.h>`. Le moteur de langage, le compilateur, le bytecode et les bindings générés appartiennent à votre plugin.

| Méthodes | Responsabilité |
| --- | --- |
| `runtimeName`, `fileExtension` | Identifier le runtime et l’extension de ses scripts |
| `capabilities` | Déclarer les fonctions prises en charge par le runtime |
| `initialize`, `shutdown` | Se rattacher au registre et libérer l’état du runtime |
| `loadScript`, `hotReloadScript`, `unloadScript` | Gérer les modules de scripts et leurs diagnostics |
| `tick`, `invokeExport` | Faire progresser l’exécution et invoquer les fonctions exportées |
| `setLimits`, `stats` | Appliquer les quotas et exposer la télémétrie |
| `setDebugHook`, `addBreakpoint`, `clearBreakpoints` | Intégrer le débogage |
| `onModuleUnregistered` | Invalider les métadonnées et bindings de modules mis en cache |

Le [runtime factice](https://github.com/MrMybal/CySigyr/blob/main/examples/MockScriptRuntimePlugin.cpp) du dépôt fournit un exemple complet d’implémentation. Il illustre le contrat et ne constitue pas un moteur de langage de production.

## Cycle de vie de l’hôte {#host}

Initialisez `ScriptHost` avec `TypeRegistry::global()`, enregistrez les instances de runtimes, puis utilisez `loadScriptAuto` pour sélectionner un runtime par extension ou effectuez un routage explicite. Conservez les handles retournés pour `invokeExport` et le déchargement. Appelez `tick(deltaSeconds)` depuis le thread choisi par l’application et `shutdown()` avant de libérer les dépendances des runtimes.

Les callbacks des runtimes s’exécutent hors des verrous de l’hôte et peuvent rappeler ses méthodes ou celles du registre. Les handles conservent leurs contrôles de génération après un arrêt et une réinitialisation ; les anciens handles restent invalides. `runtimeNames()` renvoie des chaînes propriétaires. Respectez les contraintes de thread du moteur de langage choisi.

## Limites et débogage {#limits}

`ScriptExecutionLimits`, également nommé `ScriptLimits`, décrit les budgets d’instructions, de mémoire, de profondeur d’appel et de temps réel ainsi que les permissions d’accès aux fichiers, au réseau et à la FFI native. Une limite numérique nulle signifie illimitée. Commencez avec `sandboxed()` ou configurez explicitement un profil.

L’hôte transmet ces paramètres ; chaque runtime externe doit les faire respecter. Déclarer une limite ne crée pas une isolation fournie par le système d’exploitation. Signalez les dépassements via `IScriptDebugHook::onLimitExceeded` et fournissez des diagnostics utiles.

Les points d’arrêt peuvent désigner une ligne source ou une valeur `nodeId` de graphe visuel. Transmettez les hooks et changements de points d’arrêt de manière cohérente, y compris aux runtimes enregistrés après la configuration. Respectez les [règles d’invalidation des modules](doc:hot-reload#caches) lorsque des types réfléchis disparaissent.
