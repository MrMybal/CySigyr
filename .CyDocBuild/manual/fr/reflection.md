---
id: reflection
title: Champs, méthodes et signaux
description: Déclarer des types canoniques et accéder correctement à leurs membres réfléchis.
section: API publique
parent: architecture
order: 30
sourceRevision: 4
---

## Déclarer les membres {#declarations}

Incluez `<cysigyr/CySigyr.h>` et `<cysigyr/Macros.h>`. Attribuez à chaque type réfléchi un nom canonique explicite et stable. `TypeId` calcule le XXH64 de ce nom ; il ne dépend pas des chaînes `typeid(T).name()` produites par le compilateur.

```cpp
struct Health {
    float hp = 100.0f;
    cysigyr::Signal<float> changed;
    void damage(float amount, float scale = 1.0f) {
        hp -= amount * scale;
        changed.emit(hp);
    }
};

CYSIGYR_REFLECT(Health, "game.Health") {
    type.field<&Health::hp>("hp", 1)
        .flags(cysigyr::FieldFlags::EditAnywhere |
               cysigyr::FieldFlags::ScriptReadWrite);
    type.method<&Health::damage>("damage", {"amount", "scale"})
        .paramDefault(1, cysigyr::Variant(1.0f));
    type.signal<&Health::changed>("changed", {"hp"});
}
```

Les identifiants de champs sont explicites et doivent rester stables pour les schémas persistés. Les paramètres par défaut des méthodes sont enregistrés avec un indice commençant à zéro. Utilisez `CYSIGYR_EDITOR_META(...)` pour les métadonnées d’éditeur et `CYSIGYR_SERIALIZATION_META(...)` pour celles de sérialisation afin que les profils allégés puissent les éliminer.

## Registre global {#global-registry}

Le programme possède le registre global : les déclarations `CYSIGYR_REFLECT` ne remplissent rien avant `main` et attendent dans une liste. Un `cysigyr::GlobalRegistryScope` au début de `main` installe un registre, y inscrit toutes les déclarations et libère tout à la fin de `main`. Un hôte peut faire de même à la main : créer un `TypeRegistry`, appeler `TypeRegistry::installGlobal(&registry)` puis `registry.registerStaticDeclarations()`. `TypeRegistry::global()` arrête le programme si aucun registre n’est installé. Les déclarations sont inscrites triées par nom canonique puis par module : l’ordre d’édition de liens ne change pas le résultat.

## Accéder et invoquer {#dispatch}

```cpp
Health health;
auto& registry = cysigyr::TypeRegistry::global();
auto object = cysigyr::AnyMutView::from(health);
cysigyr::Variant args[] = {cysigyr::Variant(25.0f)};
auto invoked = registry.invoke(object, "damage", args);
if (!invoked.ok()) return 1;
auto hp = registry.getField(object, "hp");
if (!hp.ok()) return 2;
```

La valeur enregistrée fournit `scale = 1.0f`. Vérifiez chaque statut et le résultat de `tryGet<T>()` avant d’utiliser sa valeur. L’accès par nom est pratique ; les surcharges avec `FieldId` / `MethodId` stables servent aux appels répétés. Consultez `staticRegistrationFailures()` pour les erreurs d’enregistrement survenues avant `main()`.

## Noms entre unités de traduction {#names}

Lorsqu’un code appelle `TypeId::of<T>()` ou `AnyView::from(object)` hors de l’unité de traduction contenant son enregistrement, déclarez le nom canonique à portée globale dans l’en-tête du type :

```cpp
CYSIGYR_DECLARE_TYPE_NAME(game::HealthComponent, "game.HealthComponent");
```

Le nom utilisé par l’enregistrement doit correspondre. Déclarez les énumérations avec `CYSIGYR_REFLECT_ENUM` et ajoutez leurs valeurs nommées avec `enumType.value(...)`.

## Héritage et durée de vie {#inheritance}

`type.base<Base>()` enregistre une base non virtuelle. Les opérations du registre sur les champs, méthodes et signaux parcourent les bases enregistrées et ajustent la vue de l’objet. `isDerivedFrom` vérifie l’ascendance et `castToBase` fournit une vue ajustée. L’héritage multiple non virtuel est pris en charge ; les bases virtuelles ne le sont pas.

Privilégiez les appels via le registre pour les membres hérités. Un appel direct à un `FieldMeta` ou `MethodMeta` mis en cache nécessite une vue du type qui le déclare. Utilisez les accès partagés aux métadonnées si un autre thread peut retirer des types et gardez l’objet lui-même vivant pendant l’appel. Consultez le [cycle des modules](doc:hot-reload).

## Callables, conteneurs et attributs de script {#extensions}

Les méthodes peuvent prendre et renvoyer `cysigyr::ScriptFunction<R(Args...)>` ; `ParamMeta::callable` et `MethodMeta::returnCallable` décrivent la signature, que le schéma exporte. Les paramètres `const T&` de types stockés dans une boîte se lient au stockage de l’argument ou à sa vue pointeur sans copie. Un paramètre `T&` est l’objet même de l’appelant : passez `Variant::fromPtr(&objet)`, de ce type exactement. L’appelant voit alors ce que la méthode y écrit ; une valeur, un nombre ou un pointeur en lecture seule est refusé avec `InvalidArgument`. `ScriptFunction<R(T&)>` et `Signal<T&>` suivent la même règle. Voir [callables](doc:scripting#callables).

Une méthode peut renvoyer `cysokl::Status` ou `cysokl::Result<T>` (0.2.2) : l’appelant de `invoke` reçoit rien (un `Variant` vide) ou le `T`, et un statut en échec est l’échec de l’appel lui-même, qu’un langage de script lève comme une erreur du script. `MethodMeta::returnTypeId` désigne ce que reçoit l’appelant : `void` pour `Status` et `Result<void>`, `T` pour `Result<T>`.

Les champs, paramètres et types de retour `cysokl::Vector<T>` et `cysokl::HashMap<K, V>` sont réfléchis comme conteneurs : `FieldMeta::sequence` (`SequenceOps`) et `FieldMeta::map` (`MapOps` : recherche par clé `Variant`, insertion ou affectation, suppression, vidage, parcours sans allocation). Chaque type de conteneur utilisé par un module est aussi enregistré comme `TypeMeta` synthétique nommé `cysokl.Vector<T>` ou `cysokl.HashMap<K,V>`, avec `TypeFlags::Sequence` ou `TypeFlags::Map`. Chaque type réfléchi offre `TypeMeta::boxCopy` / `boxMove` pour copier ou déplacer une instance dans un `Variant`.

`scriptAttribute(clé, valeur)` sur les constructeurs de types, champs, méthodes, signaux et énumérations enregistre les noms exposés aux scripts et les dépréciations (`cysigyr::script_attr::kName`, `kLibrary`, `kHidden`, `kDeprecated`, `kDeprecatedSince`, `kDeprecatedReplacement`). Ils n’existent qu’avec les bindings de script et apparaissent comme `"scriptAttributes"` dans le schéma. `TypeFlags::Namespace` marque un type qui ne fait que regrouper des fonctions statiques.
