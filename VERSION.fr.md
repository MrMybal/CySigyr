# Historique des versions de CySigyr

Version actuelle de la bibliothèque : **0.3.0**, **en développement** (tout ce qui suit 0.1.0 figure dans la rubrique Non publié). [English](VERSION.md).

## Non publié

Audit de la bibliothèque (2026-12-22), 0.3.0, **époque ABI 3** : recompilez chaque module et chaque plugin avec ces
en-têtes (un objet compilé avec 0.2 ne se lie pas : `CYSIGYR_ABI_EPOCH`). L’empreinte de schéma d’un registre existant
ne change pas ; seule la ligne `cysigyrVersion` d’un `.cysigyr.json` exporté change. Des appels qui faisaient en silence
autre chose que ce qui était demandé échouent désormais :

- **B1 — un paramètre `T&` est l’objet même de l’appelant** (méthode, `ScriptFunction<R(T&)>`, `Signal<T&>`), donné par
  un pointeur vers ce type exactement (`Variant::fromPtr`, `CYSIGYR_VARIANT_PTR`). C’était une copie : l’appel
  réussissait et ce que la fonction écrivait était perdu. Tout autre argument (une valeur, un nombre, un pointeur en
  lecture seule) est désormais `InvalidArgument`, et la fonction n’est pas appelée. Un abonné brut ou un script qui
  écoute un `Signal<T&>` reçoit un pointeur typé au lieu d’une valeur. Un abonné typé ne fait plus sa propre
  copie d’un gros `const T&`, quel que soit le signal.
- **B4 — un nombre fini hors de la plage de f32**, donné à un paramètre ou à un champ `f32`, est `OutOfRange` ; il
  devenait un infini. NaN et les infinis passent toujours.
- **B6 — un entier hors de la plage d’une énumération** est `OutOfRange` (300 pour une énumération sur `u8` donnait 44).
  `Variant::tryGet<E>` ne rend rien dans ce cas. Une énumération sur `u64` accepte les nombres au-delà du plus grand
  `i64`.
- **B7 — une émission dynamique dont les arguments ne se convertissent pas** (`TypeRegistry::emitSignal`,
  `SignalMeta::emit`, `cysigyr_emit_signal`) rend l’erreur de conversion et n’appelle aucun abonné ; elle réussissait en
  sautant les abonnés typés. Environ 5 ns de plus par émission ; `Signal::emit`, depuis le C++, ne change pas.
- **A2 — une description qui contient des doublons est refusée** : deux champs de même nom ou de même identifiant, deux
  méthodes (surcharges comprises), deux signaux ou deux valeurs d’énumération de même nom. `registerType` /
  `registerEnum` rendent `InvalidArgument` et nomment le type et le membre. Avant, le second était inaccessible.
- **A1 — une `ScriptFunction` qui renvoie une `std::string_view`** ne compile plus (`static_assert`) : la vue désignait
  une valeur déjà détruite. Renvoyez une `std::string`. Un paramètre `T&` qu’un pointeur typé ne peut
  pas désigner (une `ScriptFunction`, `long`…) ne compile pas non plus.
- **B9 — ABI C.** Une structure ou un conteneur n’a pas de genre en C : en résultat, c’est `CYSIGYR_ERR_NOT_SUPPORTED`
  (c’était `VOID` avec `CYSIGYR_OK`) ; en argument d’un rappel de signal ou d’un appelable C, c’est un
  `CYSIGYR_VARIANT_CONST_PTR` vers l’objet (c’était `VOID`).
- **B9 — `ScriptDebugGate::close` depuis un thread garé** s’arrête par une erreur fatale qui dit quoi appeler à la
  place ; l’appel se bloquait pour toujours.

Corrigé sans nouveau refus :

- **B5 — un nombre à virgule entier pour un entier non signé** (`3.0` pour un `u32`) est accepté, comme il l’était déjà
  pour un entier signé. Les langages de script dont le seul nombre est un double en ont besoin.
- **B2 — `ScriptHost` n’appelle jamais un runtime sous le verrou de ses réglages** : un runtime ou un script qui
  rappelait l’hôte depuis `setLimits`, `setDebugHook`, `setSourceBreakpoints`… pouvait se bloquer avec un autre thread.
  Les réglages modifiés pendant l’inscription d’un runtime lui parviennent. Un crochet de débogage doit survivre aux
  appels en cours quand on le remplace (`docs/ScriptRuntimeContract.md`).
- **B3 — une déclaration statique refusée prend la relève** quand le type qui tenait son nom quitte le registre : un
  module rechargé sous une nouvelle DLL avant le déchargement de l’ancienne garde ses types. Son entrée quitte alors
  `staticRegistrationFailures()`, qui la conservait.
- **B8 — `TypeRegistry::fieldIdCollisions()`** (nouveau) liste les champs qu’un identifiant n’atteint pas à travers un
  type dérivé, parce que ce type, ou une autre base, utilise le même identifiant. `registerStaticDeclarations()` les
  écrit aussi dans la trace quand elle est active.
- **B9 — `EnumMeta::fromString`** (et `cysigyr_enum_from_string`) relit les drapeaux qu’écrit `formatValue`, y
  compris les bits sans nom (`"A | 8"`), et le nombre d’une valeur déclarée (`"1"`). Une énumération sans drapeaux
  refuse toujours un nombre qu’aucune valeur ne porte.
- **O1 — les lectures du registre depuis plusieurs threads ne se ralentissent plus** : sur 8 threads, `getField` par nom
  passe de 562 à 36 ns et `invokeConst` de 261 à 39 ns ; un thread seul paie environ 1 ns de plus
  (`docs/Validation.md`). Une inscription attend tous les lecteurs.

- Tests : `cysigyr_audit_20261222_regression`, `cysigyr_debug_gate_closed_from_parked` / `_from_task`,
  `cysigyr_refuses_view_return` / `_off`, `cysigyr_refuses_callable_reference`, et deux cas dans
  `cysigyr_schema_and_cabi_regression`. Deux tests plus anciens disaient le contraire de B3 et suivent la nouvelle règle
  (`AuditRegression`, `StaticDeclarationRegression`).
- Validé avec CySokl `b88303472da2a3a6e86ddce0ceeb528a15d5553a` (0.5.0), CySkalyr
  `b4b8621e21ef0fc85f94156796307039491a6b0b` (0.12.1), CyKive `f704258ddd10c7dac59f61403b83603bce7299b6` (0.6.0).

Deuxième envoi de Cyngine (2026-12-16), 0.2.2 : un ajout, sans changement d’ABI (époque ABI 2, mêmes empreintes de
schéma pour les registres existants). Signalé par Cyngine (fiche du 2026-12-13), trouvé avec CyBryd.

- **Méthodes qui peuvent refuser.** Une méthode liée peut renvoyer `cysokl::Status` ou `cysokl::Result<T>` (y compris
  `Result<void>`) ; avant, une telle méthode ne pouvait pas être décrite du tout. `invoke` donne à l’appelant un
  `Variant` vide ou le `T`, et un statut en échec est l’échec de l’appel, qu’un langage de script lève comme une erreur
  du script : une fonction de l’hôte peut désormais refuser ce qu’un script lui demande. `MethodMeta::returnTypeId`,
  `returnCallable` et la déclaration des conteneurs désignent ce que reçoit l’appelant (`void` pour `Status`, `T` pour
  `Result<T>`). `detail::MethodReturnTraits` dans `reflect/TypeBuilder.h`. Test : `cysigyr_method_result`
  (`tests/MethodResultRegression.cpp`, 3 cas).
- **Trace par défaut.** Quand `CYSIGYR_TRACE_ENABLED` n’est pas défini (sources compilées par la construction d’un
  hôte), les sources suivent `CYINSIGHTLIB_ENABLED`, comme CySokl, CySkalyr et CyKive (`src/core/Trace.h`). La
  construction CMake le définit toujours d’après `CYSIGYR_TRACE`. Test : `cysigyr_trace_follows_cyinsight` (et `_on`
  avec la trace), vérifications à la compilation.
- Validé avec CySokl `13c1011ae2cc3517fa9eafcfdfc5ba9bfc91cf00` (0.4.0), CySkalyr
  `87ec6dd4d0ba06aa3166f7659ae8d1923395a54b` (0.12.1), CyKive `e0543b77a3b23e460168c22264fe17bc267e7062` (0.5.0),
  CyInsightLib `bc844721f2c1be0d037cc506be4f7d0d921329a4` (0.1.1).

Mise à jour des dépendances (2026-12-04), 0.2.1 : aucun changement d’interface, d’ABI ni de comportement (époque ABI 2,
mêmes empreintes de schéma).

- Validé avec CySkalyr 0.12.0 (`a1414a456c77c6c38cd94f8012d2d67cb36ef8bf`) depuis ses préfixes officiels. CySkalyr
  0.12.0 ne change aucun résultat de 0.11 et n’ajoute que des types dans ses en-têtes ; `CYSIGYR_WITH_CYSKALYR`
  demande toujours un paquet `CySkalyr` sans version figée. Les sources de CySigyr ne changent pas.
- Validé aussi avec CySokl `a2a6c2db879d62883dbf362215f814ddb6dfc73e` (0.3.1), CyKive
  `66360a64f3577ac2f4da02e3fe56f77870a0cf01` (0.5.0), CyInsightLib `bc844721f2c1be0d037cc506be4f7d0d921329a4`
  (0.1.1).
- La page d’accueil du manuel et `cydoc.config.json` donnent la version courante (elles indiquaient encore 0.1.0).

Ajouts au contrat de script pour CyBryd (2026-12-04), époque ABI 2. Rien ci-dessous ne change le comportement du code
qui ne s’en sert pas, mais la compatibilité binaire avec 0.1 est rompue : **recompilez chaque plugin et module avec les
en-têtes 0.2.**

Changements cassants ou touchant les sources :

- **Rupture (binaire) — époque ABI 2.** Nouvelles fonctions virtuelles ajoutées à la fin d’`IScriptRuntime` et
  d’`IScriptDebugHook`, nouveaux membres dans `TypeMeta`, `FieldMeta`, `EnumMeta`, `MethodMeta`, `SignalMeta`,
  `ParamMeta`, `ScriptLoadRequest`, `ScriptBreakpoint`, `ScriptStackFrame`, `ScriptDiagnostic`. `CYSIGYR_ABI_EPOCH`
  rejoint la garde à l’édition de liens : un objet compilé avec les en-têtes 0.1 ne se lie plus à un Core 0.2
  (`LNK2038 'CYSIGYR_ABI_EPOCH'` avec MSVC / clang-cl ; le symbole de garde devient
  `cysigyr_abi_cfg_A2_E<e>_S<s>_Z<z>`).
- **Sources — `VariantKind::Callable`** est ajouté à la fin de `VariantKind` (valeurs existantes inchangées). Un
  `switch` exhaustif sur `VariantKind` sans `default` produit un avertissement (`-Wswitch`, erreur avec `-Werror`).
- **Sources — initialisation d’agrégats.** L’initialisation positionnelle ou partiellement désignée de
  `ScriptLoadRequest`, `ScriptBreakpoint`, `ScriptStackFrame` ou `ScriptDiagnostic` déclenche désormais
  `-Wmissing-field-initializers` / `-Wmissing-designated-field-initializers` (erreurs avec `-Werror`). Construisez par
  défaut puis affectez les champs.
- **ABI C — code de statut.** Un statut `InvalidState` est rapporté par le nouveau `CYSIGYR_ERR_INVALID_STATE` (9) au
  lieu de `CYSIGYR_ERR_INTERNAL`.
- **ABI C — propriété.** Un callable dans un variant écrit par la bibliothèque (`cysigyr_get_field`,
  `cysigyr_invoke_*`, `cysigyr_callable_call`, `cysigyr_script_host_invoke_export`) est une référence possédée par
  l’appelant : libérez-la avec `cysigyr_callable_release` ou `cysigyr_variant_release`. Les variants des types 0.1 ne
  possèdent rien.
- **Contenu du registre et des schémas.** Chaque `cysokl::Vector<T>` / `cysokl::HashMap<K, V>` utilisé par un champ,
  un paramètre ou un type de retour réfléchi apparaît aussi comme type synthétique (`cysokl.Vector<T>`,
  `cysokl.HashMap<K,V>`) dans le registre, dans `typeCount()` et dans les schémas exportés (le hash du schéma d’un tel
  registre change une fois).

Ajouts :

- Ajouté : **contextes d’exécution** — `ScriptContextId`, `ScriptLoadRequest::context`,
  `ScriptHost::setContextLimits` / `clearContextLimits` / `contextLimits` / `hasContextLimits`,
  `IScriptRuntime::setContextLimits` / `clearContextLimits`, capacité `ExecutionContexts`. Un contexte autre que celui
  par défaut sur un runtime sans cette capacité est refusé avec `NotSupported`.
- Ajouté : **callables** — `ScriptCallable` (handle à compteur de références, invalidation, `InvalidState` après la
  disparition de la cible), `VariantKind::Callable` (`sizeof(Variant)` reste 32, les copies n’allouent rien),
  `ScriptFunction<R(Args...)>` (appels typés renvoyant `cysokl::Result<R>`, repli sur `std::function` avec
  `CYSIGYR_ENABLED=0`), `makeScriptCallable`, `ParamMeta::callable`, `MethodMeta::returnCallable`, clés de schéma
  `"callable"` / `"returnCallable"`.
- Ajouté : **diagnostics** — `ScriptDiagnostic::endLine`, `endColumn`, `code`.
- Ajouté : **débogage asynchrone (modèle DAP)** — bits de capacité `AsyncDebugging`, `Pause`,
  `ConditionalBreakpoints`, `HitCounts`, `LogPoints`, `ExceptionBreakpoints`, `Evaluate`, `Variables`, `Columns` ;
  `IScriptRuntime::debugResume`, `debugPause`, `debugThreads`, `stackTrace`, `scopes`, `variables`, `evaluate`,
  `setSourceBreakpoints`, `setExceptionBreakMode` (`NotSupported` par défaut) ; `IScriptDebugHook::supportsAsyncStops`,
  `onStopped`, `onContinued` ; `ScriptStopEvent`, `ScriptDebugThread`, `ScriptDebugScope`, `ScriptDebugVariable`,
  `ScriptBreakpointStatus`, `ScriptExceptionBreakMode` ; `ScriptBreakpoint::id`, `column`, `condition`,
  `hitCondition`, `logMessage` ; `ScriptStackFrame::frameId`, `threadId`, `column` ;
  `ScriptHost::setSourceBreakpoints`, `setExceptionBreakMode` ; utilitaire `ScriptDebugGate` (garer, reprendre,
  exécuter sur le thread arrêté, demandes de pause, fermeture).
- Ajouté : **attributs de script** — `scriptAttribute(clé, valeur)` sur chaque constructeur, `scriptAttributes`
  (`ScriptAttributeSet`, de la taille d’un pointeur tant qu’il est vide) sur les métadonnées de types, champs,
  méthodes, signaux et énumérations avec `CYSIGYR_WITH_SCRIPT_BINDINGS`, clés dans `cysigyr::script_attr`, clé de
  schéma `"scriptAttributes"` ; `TypeFlags::Namespace`.
- Ajouté : **conteneurs et liaison** — champs `cysokl::HashMap<K, V>` (`FieldMeta::map`, `MapOps` avec recherche et
  parcours sans allocation), `TypeMeta` synthétiques de conteneurs (`TypeFlags::Sequence` / `Map`,
  `TypeMeta::sequence` / `map`), `TypeMeta::boxing` / `boxCopy` / `boxMove`, `Variant::tryView<T>()` ; les paramètres
  `const T&` de types en boîte se lient sur place (sans copie) et `extract<T>()` copie depuis une vue pointeur du type
  exact. `SequenceOps` déménage dans `<cysigyr/reflect/ContainerOps.h>` (toujours inclus par `FieldMeta.h`).
- Ajouté : **ABI C** — `CYSIGYR_VARIANT_CALLABLE`, `cysigyr_callable_vtable_t`, `cysigyr_callable_create` / `retain` /
  `release` / `invalidate` / `is_valid` / `call`, `cysigyr_variant_release` ; nouvel en-tête
  `<cysigyr/c_api/cysigyr_script_c.h>` (hôte de scripts : durée de vie, limites de chaque contexte, chargement,
  rechargement à chaud, déchargement, `invoke_export`, `tick` ; un hôte C++ confie le sien avec
  `cysigyr_script_host_from_cpp`).
- Tests : `cysigyr_script_extensions_regression`, `cysigyr_callable_container_regression` ; callables et hôte de
  scripts dans `CAbiPureCTest.c` / `SchemaAndCAbiRegression.cpp` ; sentinelles de suppression pour `scriptAttribute` ;
  mesures des callables (copie de Variant 2,9 ns, appel 2,6 ns, appel de `ScriptFunction` 5,6 ns, 0 allocation).
- Non ajouté : fonctions libres réfléchies (exposez-les comme méthodes statiques d’un type `TypeFlags::Namespace`).

Traçage CyInsightLib 0.1.1 facultatif (2026-12-04), désactivé par défaut ; une compilation OFF est inchangée et
n’a besoin d’aucun SDK :

- Ajouté : options CMake `CYSIGYR_TRACE` (OFF) et `CYSIGYR_TRACE_FETCH` (ON), `cmake/CySigyrTrace.cmake` (une cible
  du parent, sinon un paquet partagé CyInsightLib 0.1.1, sinon `v0.1.1`, commit `bc844721` ; un runtime statique est refusé),
  définition `CYSIGYR_TRACE_ENABLED` exportée par `CySigyr::Headers`, variable de paquet `CySigyr_TRACE_ENABLED` et
  `find_dependency(CyInsightLib 0.1.1)` dans un paquet instrumenté. Seuls les fichiers `.cpp` sont instrumentés (lien
  privé) : consommateurs instrumentés ou non partagent la même ABI.
- Ajouté : scopes `CySigyr/Registry/*`, `CySigyr/Schema/*`, `CySigyr/Script/*`, `CySigyr/Debug/Parked` ; un site par
  runtime pour ses exports et ses ticks (`CySigyr/Script/<runtime>/InvokeExport`, `/Tick`, créés à l’enregistrement
  et retrouvés quand le runtime se réenregistre) ; valeurs `CySigyr/Registry/Types`, `CySigyr/Script/Runtimes` ;
  échecs d’enregistrement statique journalisés en avertissement. L’application possède la session ; CySigyr n’en crée
  jamais.
- Ajouté : exemple `CyInsightCapture` (vérifie sa propre capture quand il est compilé avec le traçage), test
  `cysigyr_trace_disabled` (aucun SDK, aucun argument évalué), `build.py --trace`, `--cyinsight-source`,
  `--cyinsight-prefix`, `--no-trace-fetch`, `validate.py --cyinsight-source`, page de manuel « Déboguer avec
  CyInsightLib ».
- Validé contre CySokl `b9a4545725c749f9423e568a0be0f49d4e69491f` (0.3.1), CySkalyr
  `24ba251218c2eb33ded0c35f72d2fa1ba6d750be` (0.11.1), CyKive `a972acb23ed6dae40ebc2f9749e9ead91a0dffe6` (0.4.1),
  CyInsightLib `bc844721f2c1be0d037cc506be4f7d0d921329a4` (0.1.1).

Correctifs et optimisations de la réflexion, de l’export de schémas et du cycle du scripting ; fiche Cyngine 4 :
validée contre les derniers commits de CySokl, CySkalyr et CyKive, avec Clang 23.1.7, dans les quatre paliers.

Fiche Cyngine (2026-12-04) :

- **Rupture — registre global fourni par l’hôte.** La bibliothèque ne crée plus de registre au premier appel.
  `TypeRegistry::installGlobal(registre)` en installe un (un registre se désinstalle quand il est détruit),
  `TypeRegistry::global()` s’arrête net (`CY_PANIC`) si aucun n’est installé, `installedGlobal()` le rend ou rend nul.
  `GlobalRegistryScope` (au début de `main`) possède, installe et remplit un registre pour un programme sans hôte.
- **Rupture — les déclarations statiques ne remplissent rien avant `main`.** `CYSIGYR_REFLECT` / `CYSIGYR_REFLECT_ENUM`
  inscrivent une `detail::StaticDeclaration` dans une liste, sans allocation. `registerStaticDeclarations()` les
  applique triées par nom canonique puis par module (indépendant de l’ordre d’édition de liens ; un nom en double garde
  le module d’identifiant le plus petit). Une déclaration construite alors qu’un registre global est installé (module
  chargé en cours d’exécution) s’y inscrit aussitôt et en sort à sa destruction. `unregisterModule`, `unregisterType`
  et `clear` rendent les déclarations de nouveau inscriptibles ; `clear` vide aussi `staticRegistrationFailures()`.
  Les enregistreurs exposent `registeredIn` / `refusedBy` au lieu de `registered`.
- Ajout : ABI C `cysigyr_registry_create`, `cysigyr_registry_destroy`, `cysigyr_install_global_registry`,
  `cysigyr_registry_register_static_declarations`, `cysigyr_release_thread_buffers` ; `cysigyr_global_registry()`
  rend NULL tant qu’aucun registre n’est installé.
- Correction : le décalage est relevé pour tout champ qui n’est pas atteint à travers une base virtuelle (les types
  avec une base qui porte des champs, une table virtuelle ou un `std::string` n’en avaient aucun).
- Ajout : vues de champ sans copie et chemins imbriqués — `FieldMeta::view`, `TypeRegistry::fieldView` (`"place.x"`),
  `getFieldPath`, `setFieldPath` ; `FieldMeta::isConstMember`.
- Ajout : champs `cysokl::String` lus et écrits en texte (nom canonique `cysokl.String`) ; noms canoniques
  `cysokl.Vector<T>` et accès élément par élément par `FieldMeta::sequence` (`SequenceOps`).
- Ajout : options CMake `CYSIGYR_CYNGINE_STRICT`, `CYSIGYR_CYNGINE_TIER`, `CYSIGYR_CURRENT_MODULE_NAME` ;
  `-Wno-c2y-extensions` pour Clang 23 (`__COUNTER__` sous `-Wpedantic`).
- Ajout : `scripts/deps.py` (derniers commits des dépendances, aucune version épinglée), `scripts/validate_cyngine.py`
  (quatre paliers, Windows et WSL, regroupement des sources), `docs/BuildManifest.md`.
- Dépendances prises dans les préfixes officiels des dépôts voisins (`scripts/prefixes.py`, chacun comparé à la
  version de son dépôt) ; `build.py`, `validate.py` et `build_android.py` les utilisent par défaut (`--deps` /
  `--deps-from-source` recompilent depuis les sources). `scripts/install_prefixes.py` publie les préfixes de CySigyr
  `build/install`, `install-shared`, `install-linux`, `install-linux-shared` et `install-android-arm64-v8a`, chacun
  testé et vérifié par `tests/consumer` ; `validate.py` installe désormais dans `build/validate-install-*`.
- Correction : le paquet installé retrouve CySkalyr / CyKive quand il a été construit avec eux ; les bibliothèques
  partagées Linux portent un chemin d’exécution vers ce qu’elles lient ; la vtable de `ScriptHost` est exportée par
  l’objet partagé Linux.
- Correction : compilation avec GCC (`CYSIGYR_DECLARE_TYPE_NAME` / `CYSIGYR_REFLECT` ne qualifient plus le trait
  spécialisé par un `::` initial ; plus d’avertissement « set but not used » pour les méthodes sans paramètre) et avec
  le NDK Android r27 (clang 18 plantait sur les opérations de boîte de `Variant`, devenues de simples fonctions).
- Validé contre CySokl `db9846efdb2c98a8ebfc3a66fae120ea63e78bb2` (0.3.0), CySkalyr
  `b4f0ab17dd084d68ef076300d04953c19e4a944f` (0.11.0), CyKive `0af1f46fc33d9d25a5928a54d0065df14bc293a3` (0.4.0).

Audit (2026-12-03) :

- Ajout : manuel hors ligne complet en anglais/français, généré avec CyDoc 0.2.0 et installé avec le paquet CMake.
- Mise à jour : README bilingues, notes de version traduites, découverte portable de CySokl (`--cysokl-prefix` / `CYSOKL_PREFIX`) et préréglages Windows.
- Correction : la documentation distingue l’invalidation de module de `IScriptRuntime` des notifications de types des observateurs du registre.
- Correction : utilisation après libération lors de la réentrance de `Signal` ; retrait différé des slots sans allocation d’instantané.
- Correction : callbacks de signaux de l’ABI C recevant plusieurs chaînes ; durées de vie documentées ; points d’entrée `noexcept` avec statut d’erreur interne ; `kind` en `int32_t` ; types `VEC2F`, `VEC4F`, `QUATF`, `UUID`.
- Correction : les enregistrements statiques ne retirent plus les types d’un autre module ; retraits avec vérification du propriétaire et `staticRegistrationFailures()`.
- Correction : vérification du type propriétaire dans `FieldMeta`, `MethodMeta` et `SignalMeta`.
- Correction : vues OwnedString de `Variant`, suppression de la conversion de `Variant(T*)` vers bool et prise en charge des entiers natifs `long` / `long long`.
- Correction : nombres JSON indépendants de la locale et comparaison complète des schémas (agencement, bases, options et indicateurs de bits).
- Correction : compilation de `field<&Derived::inheritedMember>` ; un prototype par `TypeBuilder` au lieu de deux instances statiques par champ.
- Modification : métadonnées conservées par `shared_ptr` dans `TypeRegistry`, notification `onTypeUnregistered` et accès par identifiants `FieldId` / `MethodId`.
- Optimisation : `cysigyr_export_schema_json` sérialise une fois pour la demande de taille et la copie grâce à un cache par thread indexé par registre et génération ; gain de 46 % sur un schéma de 626 Ko.
- Ajout : `TypeRegistry::generation()`, valeur unique dans le processus qui change à chaque modification de l’ensemble enregistré.
- Optimisation : index aplati par type pour les membres hérités, reconstruit au besoin après les modifications d’enregistrement ; gains MSVC Release de 32 % pour `getField`, 38 % pour `setField`, 18 % pour `invoke` et 26 % pour `castToBase`.
- Modification : appels aux runtimes hors des verrous de `ScriptHost`, générations de handles conservées après `shutdown` et chaînes propriétaires retournées par `runtimeNames()`.
- Modification : compteur d’identifiants de connexions de signaux unique dans le processus, exporté par Core.
- Modification : constructeur `FieldId(u32)` explicite et `TypeId::of<T>()` constant à la compilation.
- Ajout : garde ABI à l’édition de liens pour les valeurs incompatibles de `CYSIGYR_WITH_*` (`AbiGuard.h`).

## 0.1.0 (2026-12-03)

Version initiale de CySigyr, bibliothèque autonome C++20 de réflexion unifiée et de contrat de scripting multi-runtimes pour Cyngine.

- Suppression totale ou granulaire à la compilation : `CYSIGYR_ENABLED=0`, `CYSIGYR_WITH_EDITOR_META`, `CYSIGYR_WITH_SCRIPT_BINDINGS`, `CYSIGYR_WITH_SERIALIZATION_META`.
- `TypeId` XXH64 stables sans `typeid(T).name()`, `Variant` de 32 octets avec stockage interne, `AnyView` / `AnyMutView`.
- `TypeRegistry` synchronisé avec `ModuleRegistrationScope` pour gérer les modules rechargeables.
- `TypeMeta`, `FieldMeta`, `MethodMeta` avec thunks rapides et paramètres par défaut, `SignalMeta`, `EnumMeta` et `TypeBuilder`.
- Export déterministe `.cysigyr.json` par `SchemaExporter` et comparaison de schémas.
- ABI C pure (`CySigyr::CAbi`, `cysigyr_c.h`).
- Contrat de scripting multi-runtimes indépendant des langages : `IScriptRuntime`, `ScriptHost`, `ScriptLimits`, `IScriptDebugHook`.

## Limites connues

- Les moteurs de langages et les bindings générés sont des plugins/outils externes.
- L’héritage virtuel réfléchi n’est pas pris en charge. Les consommateurs runtime doivent utiliser les mêmes options ABI de métadonnées.
- Les préréglages Linux, macOS et Android demandent une validation sur leurs plateformes respectives.
- Aucune liste distincte des tickets de bugs ouverts n’est maintenue ici. Consultez le [suivi des problèmes](https://github.com/MrMybal/CySigyr/issues) et le [manuel](Documentation/Documentation.html#/fr/troubleshooting/limitations).
