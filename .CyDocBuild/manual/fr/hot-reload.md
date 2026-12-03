---
id: hot-reload
title: Cycle des modules et rechargement
description: Enregistrer les métadonnées d’un plugin et coordonner le déchargement des DLL.
section: Intégration
parent: architecture
order: 40
sourceRevision: 1
---

## Enregistrer les types d’un module {#registration}

Attribuez un `ModuleId` stable à chaque module rechargeable. Une portée d’enregistrement retire ses entrées à sa destruction :

```cpp
const auto module = cysigyr::ModuleId::fromName("GameplayPlugin");
cysigyr::ModuleRegistrationScope scope(cysigyr::TypeRegistry::global(), module);
scope.reflect<Health>("game.Health", [](auto& type) {
    type.template field<&Health::hp>("hp", 1);
});
```

Cet exemple suppose le type `Health` du guide de réflexion. Utilisez cette portée à la place de son enregistrement statique. Pour les enregistrements statiques d’un plugin, définissez `CYSIGYR_CURRENT_MODULE_NAME` sur sa cible avec son nom canonique de module entre guillemets.

## Décharger dans un ordre maîtrisé {#unload}

1. Bloquez les nouveaux appels au plugin et attendez la fin des opérations en cours.
2. Arrêtez/déchargez ses scripts et libérez les objets dont les méthodes ou destructeurs résident dans la DLL.
3. Déconnectez les callbacks du module des signaux durables de l’hôte avec `disconnectModule(module)`.
4. Détruisez la portée d’enregistrement ou appelez `TypeRegistry::unregisterModule(module)` pendant que la DLL est encore chargée.
5. Invalidez les caches de l’application et libérez les métadonnées retenues avant de décharger la DLL.

Les notifications du registre s’exécutent hors de son verrou pendant que les métadonnées retirées sont encore vivantes. `ScriptHost` transmet l’invalidation aux runtimes enregistrés. La propriété partagée des métadonnées conserve les descriptions ; elle ne conserve pas le code exécutable après le déchargement d’une DLL par le système. L’application gère l’arrêt des appels et la durée de vie des objets.

## Entretenir les caches {#caches}

Utilisez `findTypeShared`, `findEnumShared` ou les résultats et instantanés partagés si un retrait peut se produire en parallèle. Les pointeurs bruts de `findType()` et `findEnum()` restent valides jusqu’au retrait de leur entrée.

`generation()` change à chaque modification de l’ensemble enregistré. Comparez cette valeur pour invalider les caches de bindings ou de schémas. Les observateurs du registre implémentent `IModuleLifecycleListener::onModuleUnregistered(ModuleId)` et peuvent redéfinir `onTypeUnregistered(TypeId, ModuleId)` pour les retraits individuels. Par défaut, la notification de type déclenche une invalidation du module. Les implémentations externes de `IScriptRuntime` reçoivent l’invalidation de module via `ScriptHost`.

Les enregistrements statiques vérifient le propriétaire au retrait pour qu’un ancien module ne supprime pas une entrée de remplacement appartenant à un autre module. Cela ne remplace pas la séquence d’arrêt coordonnée par l’hôte.
