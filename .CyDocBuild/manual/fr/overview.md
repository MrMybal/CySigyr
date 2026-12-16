---
id: overview
title: CySigyr
description: Réflexion et contrats de scripting pour les applications et plugins C++20.
section: Guide
order: 0
sourceRevision: 2
previous:
next: quickstart
---

## Décrire une fois, exploiter partout {#purpose}

CySigyr 0.2.2 fournit des métadonnées de réflexion et un contrat de scripting indépendant des langages pour l’écosystème Cyngine. Utilisez-le pour exposer des champs C++ dans un éditeur, invoquer des méthodes dynamiquement, connecter des signaux ou exporter un schéma destiné aux outils externes.

L’application enregistre des noms canoniques de types et leurs membres publics. `TypeRegistry` résout ces descriptions ; `Variant` transporte les valeurs et `AnyView` / `AnyMutView` désignent des objets existants. Ces vues ne prolongent pas la durée de vie des objets.

Les moteurs de langages de script sont des plugins externes. CySigyr fournit leur contrat et leur orchestration avec `ScriptHost` ; il n’embarque pas de moteur Lua, Luau, C#, AngelScript ou WASM.

## Choisir un point de départ {#getting-started}

- [Compiler et intégrer la bibliothèque](doc:quickstart).
- [Choisir les cibles CMake et le mode de liaison](doc:architecture).
- [Déclarer des champs, méthodes et signaux réfléchis](doc:reflection).
- [Gérer l’enregistrement et le déchargement des plugins](doc:hot-reload).
- [Implémenter un runtime de scripting](doc:scripting).
- [Utiliser l’ABI C et l’export de schémas](doc:schema).
- [Configurer les profils de suppression de métadonnées](doc:profiles).
- [Résoudre les problèmes d’intégration courants](doc:troubleshooting).

## Lire le manuel {#reading}

Ouvrez `Documentation.html` avec son dossier `DocData/` complet à côté. Le lecteur fonctionne depuis les fichiers locaux. Choisissez English ou Français, parcourez l’arborescence ou utilisez Ctrl+K pour chercher un type ou une tâche. Les liens contextuels conservent les identifiants de page et de section entre les langues.

CySigyr est en développement. Consultez les [notes de version](https://github.com/MrMybal/CySigyr/blob/main/VERSION.fr.md), le [suivi des problèmes](https://github.com/MrMybal/CySigyr/issues) et les [limites](doc:troubleshooting#limitations) pour choisir une compilation adaptée à votre projet.

Lisez la [licence et le périmètre des dépendances](doc:license) avant de distribuer la bibliothèque et ce manuel.
