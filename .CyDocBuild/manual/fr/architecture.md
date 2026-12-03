---
id: architecture
title: Cibles et architecture
description: Sélectionner les couches utiles et partager le registre entre modules.
section: Intégration
parent: overview
order: 20
sourceRevision: 1
---

## Couches {#layers}

```diagram
{"type":"flow","title":"Consommateurs de réflexion","description":"Les déclarations de l’application alimentent le registre utilisé par les éditeurs, plugins de scripting et outils de schémas.","nodes":[{"id":"app","label":"Déclarations C++","x":0,"y":0},{"id":"registry","label":"TypeRegistry","x":240,"y":0},{"id":"consumers","label":"Éditeurs et plugins","x":480,"y":0}],"edges":[{"from":"app","to":"registry","label":"enregistrer"},{"from":"registry","to":"consumers","label":"inspecter / invoquer"}]}
```

| Cible CMake | Rôle et dépendance |
| --- | --- |
| `CySigyr::Headers` | Configuration, identifiants, vues et macros ; dépend de `CySokl::CySokl` |
| `CySigyr::Core` | Valeurs, métadonnées de réflexion, registre et export de schémas ; utilise Headers |
| `CySigyr::ScriptContract` | Interfaces de runtime/débogage et `ScriptHost` ; utilise Core |
| `CySigyr::CAbi` | Interface C pure ; utilise Core |
| `CySigyr::CySigyr` | Couches runtime disponibles, ou Headers seul lorsque la réflexion est désactivée |

## Liaison statique ou partagée {#linking}

La compilation statique par défaut convient à un exécutable monolithique. Si un hôte et ses plugins doivent partager `TypeRegistry::global()`, compilez avec `CYSIGYR_BUILD_SHARED=ON` et liez tous les modules participants aux mêmes bibliothèques partagées. Des copies statiques distinctes produisent des registres distincts.

Déployez les bibliothèques partagées `cysigyr_core`, `cysigyr_script` et `cysigyr_cabi` correspondant aux cibles utilisées. Les exports CMake propagent les définitions de liaison partagée. Ne mélangez pas des bibliothèques utilisant des [options de métadonnées](doc:profiles#abi) différentes.

Utilisez le paquet installé avec `find_package(CySigyr CONFIG REQUIRED)` ou ajoutez les sources dans un projet parent après avoir fourni `CySokl::CySokl`. CMake ne récupère aucune dépendance sur le réseau. Les recherches optionnelles de paquets `CYSIGYR_WITH_CYSKALYR` et `CYSIGYR_WITH_CYKIVE` sont désactivées par défaut ; activer une recherche ne réalise pas une intégration complète dans les consommateurs.

## Propriété et concurrence {#ownership}

`Variant` occupe 32 octets avec un alignement de 8 octets. Son stockage interne couvre les valeurs primitives courantes et les chaînes courtes propriétaires. Les chaînes propriétaires plus longues peuvent allouer de la mémoire. `AnyView` et `AnyMutView` sont des vues non propriétaires de 16 octets ; les objets restent à la charge de l’appelant.

Les opérations du registre synchronisent les tables de métadonnées. Les résultats d’accès partagés conservent les métadonnées pendant les appels, mais ne retiennent ni l’objet C++ réfléchi ni la DLL du plugin. Synchronisez les modifications concurrentes d’un même objet et respectez la [séquence d’arrêt du module](doc:hot-reload#unload).

Les appels aux runtimes de scripting s’exécutent en dehors des verrous de `ScriptHost`. Chaque runtime conserve ses propres contraintes de thread d’exécution. Synchronisez les opérations sur les signaux entre threads ; les modifications réentrantes effectuées par un callback sur le thread d’émission sont prises en charge.
