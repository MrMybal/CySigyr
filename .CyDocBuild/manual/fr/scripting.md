---
id: scripting
title: Runtimes de scripting externes
description: Implémenter IScriptRuntime, router les scripts et appliquer les limites d’exécution.
section: API publique
parent: architecture
order: 50
sourceRevision: 3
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
| `setContextLimits`, `clearContextLimits` | Appliquer les limites de chaque [contexte d’exécution](doc:scripting#contexts) |
| `setDebugHook`, `addBreakpoint`, `clearBreakpoints` | Intégrer le débogage |
| `debugResume`, `debugPause`, `stackTrace`, `scopes`, `variables`, `evaluate`, `setSourceBreakpoints` | Servir un [débogueur asynchrone](doc:scripting#async-debugging) |
| `onModuleUnregistered` | Invalider les métadonnées et bindings de modules mis en cache |

Le [runtime factice](https://github.com/MrMybal/CySigyr/blob/main/examples/MockScriptRuntimePlugin.cpp) du dépôt fournit un exemple complet d’implémentation. Il illustre le contrat et ne constitue pas un moteur de langage de production.

## Cycle de vie de l’hôte {#host}

Initialisez `ScriptHost` avec `TypeRegistry::global()`, enregistrez les instances de runtimes, puis utilisez `loadScriptAuto` pour sélectionner un runtime par extension ou effectuez un routage explicite. Conservez les handles retournés pour `invokeExport` et le déchargement. Appelez `tick(deltaSeconds)` depuis le thread choisi par l’application et `shutdown()` avant de libérer les dépendances des runtimes.

Les callbacks des runtimes s’exécutent hors des verrous de l’hôte et peuvent rappeler ses méthodes ou celles du registre. Les handles conservent leurs contrôles de génération après un arrêt et une réinitialisation ; les anciens handles restent invalides. `runtimeNames()` renvoie des chaînes propriétaires. Respectez les contraintes de thread du moteur de langage choisi.

## Limites et débogage {#limits}

`ScriptExecutionLimits`, également nommé `ScriptLimits`, décrit les budgets d’instructions, de mémoire, de profondeur d’appel et de temps réel ainsi que les permissions d’accès aux fichiers, au réseau et à la FFI native. Une limite numérique nulle signifie illimitée. Commencez avec `sandboxed()` ou configurez explicitement un profil.

L’hôte transmet ces paramètres ; chaque runtime externe doit les faire respecter. Déclarer une limite ne crée pas une isolation fournie par le système d’exploitation. Signalez les dépassements via `IScriptDebugHook::onLimitExceeded` et fournissez des diagnostics utiles.

Les points d’arrêt peuvent désigner une ligne source ou une valeur `nodeId` de graphe visuel. Transmettez les hooks et changements de points d’arrêt de manière cohérente, y compris aux runtimes enregistrés après la configuration. Respectez les [règles d’invalidation des modules](doc:hot-reload#caches) lorsque des types réfléchis disparaissent.

## Contextes d’exécution {#contexts}

Un `ScriptContextId` (`u32`, `kDefaultScriptContext` vaut 0) est un domaine d’isolation doté de ses propres limites : gameplay, un contexte par mod en bac à sable, outils d’éditeur. Renseignez `ScriptLoadRequest::context` au chargement d’un module ; ses exports et les callables qu’il crée s’exécutent sous les limites de ce contexte, quel que soit l’appelant. `ScriptHost::setContextLimits` et `clearContextLimits` transmettent les changements à chaque runtime, y compris à ceux enregistrés plus tard ; `contextLimits` renvoie les limites effectives et un contexte sans limites propres utilise celles du contexte par défaut.

Un runtime applique les contextes en déclarant `ScriptRuntimeCapabilities::ExecutionContexts` et en redéfinissant `setContextLimits` / `clearContextLimits`. Charger ou recharger à chaud dans un autre contexte que 0 sur un runtime sans cette capacité échoue avec `NotSupported` : un module en bac à sable ne reçoit jamais en silence le budget par défaut.

## Callables {#callables}

`VariantKind::Callable` transporte un `ScriptCallable` : une fermeture de script confiée au C++ ou une fonction C++ confiée à un script. C’est un handle de la taille d’un pointeur, à compteur de références ; sa copie n’alloue rien et `sizeof(Variant)` reste 32. Un runtime crée ses callables avec `ScriptCallable::create(ops, target)`, où `ScriptCallableOps` a une durée de stockage statique, et appelle `invalidate()` quand la cible disparaît (déchargement, rechargement à chaud, arrêt). Les appels suivants renvoient `InvalidState` au lieu de toucher un état libéré. `invalidate()` n’attend pas un appel déjà en cours : la fonction `call` du runtime doit vérifier elle-même qu’il est encore vivant.

Le code C++ utilise la vue typée `ScriptFunction<R(Args...)>` : les méthodes réfléchies la prennent ou la renvoient, et son appel renvoie `cysokl::Result<R>`. Enveloppez des fonctions C++ avec `ScriptFunction::fromCpp` ou `makeScriptCallable`. Avec `CYSIGYR_ENABLED=0`, elle devient une simple enveloppe de `std::function` à la même syntaxe d’appel.

## Débogage asynchrone {#async-debugging}

Le modèle bloquant, où `onBreakpoint` bloque le thread de script et renvoie l’action suivante, reste disponible. Les runtimes qui déclarent `AsyncDebugging` prennent aussi en charge un modèle de type DAP lorsque `supportsAsyncStops()` du hook renvoie vrai : le runtime gare le thread arrêté et appelle `onStopped` ; le débogueur appelle ensuite `debugThreads`, `stackTrace`, `scopes`, `variables` et `evaluate` depuis son propre thread, reprend avec `debugResume` ou arrête un thread en cours avec `debugPause`. `ScriptHost::setSourceBreakpoints` route par extension les ensembles de points d’arrêt DAP et `setExceptionBreakMode` atteint chaque runtime doté de la capacité. Chaque nouvelle requête renvoie `NotSupported` par défaut.

`ScriptDebugGate` aide à implémenter ce modèle : `park` bloque le thread de script, `runOnStoppedThread` exécute les tâches d’inspection sur le thread garé (la plupart des machines virtuelles l’exigent), `resume` le libère, `requestPause` / `consumePauseRequest` gèrent les pauses aux points sûrs et `close` libère chaque thread garé avec `Abort`. N’appelez jamais `close` depuis un thread garé (`onStopped`, une tâche d’inspection) : l’appel attendrait son propre thread, et s’arrête donc par une erreur fatale. Utilisez-y `resume(kAllScriptThreads, ScriptDebugAction::Abort)`.

Les diagnostics portent une plage source (`endLine`, `endColumn`) et un `code` stable pour les éditeurs.
