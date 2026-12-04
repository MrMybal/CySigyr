---
id: troubleshooting
title: Dépannage et limites
description: Diagnostiquer les problèmes de paquets, d’enregistrement, d’ABI et de durée de vie.
section: Guide
parent: overview
order: 80
sourceRevision: 2
---

## Paquet introuvable {#packages}

Si CMake ne trouve pas CySokl ou CySigyr, faites pointer `CMAKE_PREFIX_PATH` vers leurs préfixes d’installation plutôt que leurs sources. Le préfixe contient `lib/cmake/CySokl` ou `lib/cmake/CySigyr`. Utilisez un nouveau dossier de compilation après un changement de générateur ou de chaîne d’outils. CMake ne télécharge pas les paquets automatiquement.

## Un type enregistré est absent {#registration}

Consultez `staticRegistrationFailures()` pour repérer les noms dupliqués ou les conflits de propriété. Vérifiez que l’unité de traduction contenant `CYSIGYR_REFLECT` est liée à l’exécutable ou au plugin ; l’éditeur de liens peut ne pas conserver un objet non référencé d’une archive statique. Vérifiez que la réflexion est activée et que les modules utilisent le même [registre partagé](doc:architecture#linking).

Si `TypeId::of<T>()` ne compile pas, déclarez son nom canonique dans l’en-tête partagé du type avec `CYSIGYR_DECLARE_TYPE_NAME`. Reprenez exactement ce nom dans l’enregistrement.

## Incompatibilité ABI ou symboles runtime absents {#link-errors}

Une erreur de garde ABI signifie que les options de métadonnées du consommateur diffèrent de celles de Core. Recompilez les deux avec le même [profil](doc:profiles#abi). Une incompatibilité sur `CYSIGYR_ABI_EPOCH` signifie que le consommateur a été compilé avec les en-têtes d’une autre version de CySigyr (0.2 correspond à l’époque 2) : recompilez les plugins binaires avec les en-têtes de la bibliothèque liée. Des symboles Core/ScriptContract/CAbi absents peuvent aussi indiquer une mauvaise cible liée ou des bibliothèques partagées manquantes au déploiement.

## Arguments invalides ou références périmées {#lifetimes}

Examinez les codes de résultat/statut avant de lire les valeurs. Fournissez des vues du bon type déclarant pour les appels directs aux métadonnées, ou laissez le registre ajuster les objets hérités. Gardez les objets vivants, copiez les chaînes C empruntées à conserver et invalidez les caches au retrait d’un module/type. La propriété partagée des métadonnées ne maintient pas une DLL chargée.

Sérialisez les accès concurrents à un même signal depuis plusieurs threads. La connexion/déconnexion réentrante dans un callback d’émission constitue un cas distinct pris en charge.

## Périmètre et limites {#limitations}

- La bibliothèque est en développement ; son numéro de version ne garantit pas la stabilité API/ABI.
- Les moteurs de langages, bindings spécifiques, wrappers générés et éditeurs visuels sont des intégrations externes.
- Les plugins de runtimes doivent appliquer les limites d’exécution ; le contrat de l’hôte seul n’est pas une isolation.
- L’héritage réfléchi prend en charge les bases non virtuelles. L’héritage virtuel n’est pas pris en charge.
- Les fonctions libres ne sont pas réfléchies en tant que telles : exposez-les comme méthodes statiques d’un type marqué `TypeFlags::Namespace`.
- La synchronisation du registre ne synchronise pas les objets de l’application et ne rend pas les pointeurs bruts de métadonnées permanents.
- Les recherches CMake optionnelles de CySkalyr/CyKive ne prouvent pas des intégrations complètes dans les consommateurs.
- Les scripts Windows couvrent MSVC/clang-cl. Les préréglages Linux, macOS et Android sont des configurations de départ à valider sur leurs propres plateformes.

Signalez les problèmes reproductibles dans le [suivi des problèmes](https://github.com/MrMybal/CySigyr/issues) avec la version de CySigyr, les options choisies, la chaîne d’outils et un exemple minimal sans données privées.
