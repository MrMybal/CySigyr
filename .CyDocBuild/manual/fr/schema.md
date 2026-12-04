---
id: schema
title: ABI C et export de schémas
description: Relier les consommateurs hors C++ et produire des schémas de réflexion déterministes.
section: API publique
parent: architecture
order: 60
sourceRevision: 2
---

## Utiliser l’interface C {#c-abi}

Liez `CySigyr::CAbi` et incluez `<cysigyr/c_api/cysigyr_c.h>`. L’en-tête utilise des types compatibles C99/C11 et convient aux outils externes P/Invoke, bindgen, ctypes ou à d’autres FFI. CySigyr ne génère pas lui-même ces bindings de langages.

| Points d’entrée | Rôle |
| --- | --- |
| `cysigyr_global_registry`, `cysigyr_type_id_from_name`, `cysigyr_module_id_from_name` | Obtenir le registre et les identifiants |
| `cysigyr_registry_find_type`, `cysigyr_registry_find_type_by_name` | Trouver les types enregistrés |
| `cysigyr_type_create_instance`, `cysigyr_type_destroy_instance` | Gérer les instances via leur type enregistré |
| `cysigyr_get_field`, `cysigyr_set_field` | Lire et écrire des valeurs réfléchies |
| `cysigyr_invoke_method`, `cysigyr_invoke_static` | Invoquer des fonctions réfléchies |
| `cysigyr_connect_signal`, `cysigyr_disconnect_signal`, `cysigyr_emit_signal` | Relier les signaux |
| `cysigyr_export_schema_json` | Demander la taille et copier un schéma du registre |
| `cysigyr_callable_create`, `_retain`, `_release`, `_invalidate`, `_is_valid`, `_call`, `cysigyr_variant_release` | Faire circuler des [callables](doc:scripting#callables) dans les deux sens |
| `cysigyr_script_host_*` (`<cysigyr/c_api/cysigyr_script_c.h>`) | Piloter un `ScriptHost` : limites des contextes, chargement, rechargement à chaud, déchargement, `invoke_export`, `tick` |

Un callable placé dans un variant écrit par la bibliothèque (sortie ou résultat) est une nouvelle référence possédée par l’appelant : libérez-la avec `cysigyr_callable_release` ou `cysigyr_variant_release`. Un callable passé en argument est emprunté pour la durée de l’appel. Appeler un callable invalidé renvoie `CYSIGYR_ERR_INVALID_STATE`. Les runtimes de script restent des plugins C++ : le moteur les enregistre et confie son hôte au C avec `cysigyr_script_host_from_cpp`.

Vérifiez les codes de statut retournés. Les points d’entrée C interceptent les erreurs internes pour éviter la propagation d’exceptions C++ à travers l’ABI. `cysigyr_variant_t::kind` est un `int32_t` contenant une valeur `cysigyr_variant_kind_t` ; conservez exactement l’agencement C dans les bindings étrangers.

## Chaînes empruntées {#strings}

Les chaînes reçues par un callback de signal ne restent valides que pendant ce callback. Les chaînes retournées par `cysigyr_get_field`, `cysigyr_invoke_method` et `cysigyr_invoke_static` restent valides jusqu’au prochain appel à l’une de ces fonctions sur le même thread. Copiez une chaîne avant de la conserver ou d’effectuer un autre appel de ce type.

## Exporter un schéma déterministe {#export}

`SchemaExporter::exportJson(registry, options)` produit un contenu `.cysigyr.json` trié par noms canoniques et clés d’attributs. `computeSchemaHash` permet aux outils d’éviter une régénération lorsque le schéma ne change pas. Le hash est identique pour les sorties compacte et indentée.

L’export C procède par une demande de taille suivie d’une copie dans un tampon fourni par l’appelant. Respectez le contrat de taille requise et de terminaison nulle de l’en-tête et gérez un tampon devenu insuffisant si les enregistrements changent entre les appels. Un cache par thread évite une seconde sérialisation tant que la génération du registre reste identique.

Des clés optionnelles décrivent les attributs de script (`"scriptAttributes"`), les paramètres et résultats callables (`"callable"`, `"returnCallable"`) et les types de conteneurs synthétiques (`"sequence"`, `"map"`).

Les nombres JSON ne dépendent pas de la locale. Les nombres flottants non finis deviennent `null`. Des outils externes peuvent exploiter les schémas pour produire des déclarations de types, palettes d’éditeur ou wrappers d’interopérabilité ; ces générateurs sont distincts de CySigyr.

## Comparer des révisions {#diff}

Capturez des instantanés avec `SchemaExporter::captureSnapshot` et comparez-les avec `SchemaExporter::diff`. `hasBreakingChanges()` identifie les changements structurels : suppressions, disposition ou bases d’un type, types/identifiants de champs, signatures ou qualificateurs de méthodes, signatures de signaux, valeurs d’énumérations ou indicateurs de bits.

D’autres changements de métadonnées peuvent être signalés sans être marqués comme incompatibles. Appliquez aussi la politique de compatibilité de sérialisation et de réseau propre à votre application.
