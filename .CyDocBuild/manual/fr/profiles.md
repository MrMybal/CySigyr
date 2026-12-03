---
id: profiles
title: Profils de suppression des métadonnées
description: Choisir les fonctions de réflexion de façon cohérente entre bibliothèque et consommateurs.
section: Intégration
parent: architecture
order: 70
sourceRevision: 1
---

## Configurer un profil {#switches}

Définissez ces options lors de la configuration CMake. Leur valeur par défaut est `ON`.

| Option CMake | Effet avec OFF |
| --- | --- |
| `CYSIGYR_ENABLED` | Retire les enregistrements de réflexion et les cibles runtime ; la cible globale devient Headers |
| `CYSIGYR_WITH_EDITOR_META` | Retire les catégories, infobulles, plages et membres de métadonnées associés à l’éditeur |
| `CYSIGYR_WITH_SCRIPT_BINDINGS` | Retire les thunks et métadonnées des méthodes/signaux ; ScriptContract n’est pas compilé |
| `CYSIGYR_WITH_SERIALIZATION_META` | Retire les métadonnées de sérialisation |

| Profil d’application | Activé | Éditeur | Scripting | Sérialisation |
| --- | --- | --- | --- | --- |
| Éditeur / développement | ON | ON | ON | ON |
| Distribution avec scripts | ON | OFF | ON | ON |
| C++ avec métadonnées de sauvegarde/réplication | ON | OFF | OFF | ON |
| C++ sans réflexion | OFF | OFF | OFF | OFF |

Par exemple, configurez une bibliothèque sans métadonnées d’éditeur :

```sh
cmake -S . -B build/shipping -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=../CySokl/build/install -DCYSIGYR_WITH_EDITOR_META=OFF
```

## Supprimer toute la réflexion {#disabled}

Configurez la bibliothèque avec `CYSIGYR_ENABLED=OFF`, ou liez le consommateur uniquement à `CySigyr::Headers` en définissant `CYSIGYR_ENABLED=0` sur ce consommateur. Les blocs de réflexion restent syntaxiquement valides mais ne produisent ni métadonnées enregistrées ni liaison au runtime. CySokl reste une dépendance d’en-têtes de la cible Headers exportée.

Utilisez les macros de métadonnées d’éditeur/sérialisation pour que leurs arguments disparaissent dans les profils allégés. La désactivation des bindings de scripts neutralise les déclarations de méthodes/signaux sans instancier leurs thunks runtime.

## Garder des options ABI cohérentes {#abi}

Les trois options de métadonnées `CYSIGYR_WITH_*` modifient les structures publiques. Compilez chaque consommateur lié au runtime avec les mêmes valeurs que Core, de préférence via les cibles exportées. Une configuration incompatible produit un diagnostic `LNK2038` avec MSVC/clang-cl ou un symbole `cysigyr_abi_cfg_E*_S*_Z*` indéfini avec les autres chaînes d’outils.

Utilisez un préfixe d’installation distinct par profil. Reconfigurez tous les modules dépendants ensemble après un changement d’option. Un consommateur utilisant uniquement les en-têtes avec la réflexion totalement désactivée ne lie pas Core et ne porte pas sa garde ABI.
