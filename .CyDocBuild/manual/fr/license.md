---
id: license
title: Licence et composants
description: Comprendre le périmètre des dépendances de la bibliothèque et du manuel.
section: Référence
order: 90
sourceRevision: 2
next:
---

## CySigyr {#library}

CySigyr est distribué sous licence MIT, copyright © 2026 MrMybal CyberAlien. Conservez le fichier `LICENSE` complet avec les copies redistribuées ou les parties substantielles. La licence autorise l’utilisation, la modification et la distribution sous réserve de préserver sa notice ; elle contient une exclusion de garantie. Lisez le [texte intégral de la licence](https://github.com/MrMybal/CySigyr/blob/main/LICENSE).

## Composants {#components}

| Composant | Conditions | Périmètre |
| --- | --- | --- |
| [CySokl](https://github.com/MrMybal/CySokl) | [MIT](https://github.com/MrMybal/CySokl/blob/main/LICENSE) | Base C++ obligatoire |
| [CySkalyr](https://github.com/MrMybal/CySkalyr) | [MIT](https://github.com/MrMybal/CySkalyr/blob/main/LICENSE) | Recherche optionnelle de paquet, désactivée par défaut |
| [CyKive](https://github.com/MrMybal/CyKive) | [MIT](https://github.com/MrMybal/CyKive/blob/main/LICENSE) | Recherche optionnelle de paquet, désactivée par défaut |
| [CyInsightLib](https://github.com/MrMybal/CyInsightLib) | [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE) | Runtime de trace partagé optionnel (`CYSIGYR_TRACE`), désactivé par défaut |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | MIT | Lecteur documentaire et outils de génération |
| marked / PrismJS | MIT | Compilation Markdown / coloration syntaxique à la génération |

Les notices documentaires complètes se trouvent dans `DocData/THIRD_PARTY_NOTICES.txt`, à côté du lecteur. CyDoc et ses outils JavaScript ne sont pas des dépendances du runtime C++. Ce manuel n’utilise aucun lecteur multimédia optionnel. Conservez les notices supplémentaires fournies par les dépendances dans votre distribution.
