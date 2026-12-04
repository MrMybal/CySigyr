# Audit de code — CySigyr 0.1.0

*Date : 2026-12-03 — périmètre : `include/`, `src/`, `CMakeLists.txt`, tests et scripts (~9 900 lignes).*

> **Mise à jour 2026-12-03 : les correctifs sont appliqués.** Voir le § 6 pour le statut de chaque point et la validation.

## Résumé

| Élément | Résultat |
| --- | --- |
| Build MSVC Release `/W4 /WX` | ✅ OK |
| Tests CTest (11 : contrats, régressions, compile-out, stripped, C ABI, exemples) | ✅ 11/11 |
| Bugs confirmés par reproduction | 🔴 **8** (programme de repro exécuté, voir § 4) |
| Problèmes de conception / robustesse | 🟠 9 |
| Optimisations proposées | 🟡 9 |

L'architecture est saine : séparation `Headers / Core / ScriptContract / CAbi` propre, compile-out réellement à coût nul (avec audit binaire des chaînes dans `validate.py`), identifiants XXH64 stables avec détection de collision, conversions numériques de `Variant` vérifiées contre les débordements, `unregisterModule` qui garde les métadonnées en vie pendant la notification des listeners, matrice de validation (statique, DLL, ASan/UBSan, OFF). Les problèmes trouvés se concentrent sur **la durée de vie** (signaux, hot-reload, pointeurs de métadonnées), **la sûreté de type des accès directs** et **l'ABI C**.

---

## 1. 🔴 Bugs critiques (confirmés)

### 1.1 `Signal::emitDynamic` — use-after-free en ré-entrance
`include/cysigyr/reflect/SignalMeta.h:336-360`

Le snapshot copie `userData` avant d'appeler les callbacks. Si le callback A déconnecte B, `disconnect()` détruit immédiatement le `userData` de B (via le deleter : pour `connect(lambda)`, c'est un `delete` du foncteur), puis la boucle appelle quand même B avec le pointeur libéré. Le commentaire « safe if a callback disconnects » est donc faux. Même problème si un callback détruit l'objet propriétaire du signal.

**Repro :** B est appelé après destruction de son `userData` → **confirmé**.

**Correctif :** compteur `emitDepth_` + suppression différée : pendant une émission, `disconnect` met `callback = nullptr` et marque le slot ; la destruction des `userData` et le compactage ont lieu quand `emitDepth_` revient à 0. Ça supprime aussi le besoin du snapshot (voir O5).

### 1.2 ABI C — arguments `string` des signaux écrasés (`thread_local` partagé)
`src/c_api/cysigyr_c.cpp:105-113`

`toCVariant` copie chaque `OwnedString` dans **un seul** `thread_local std::string`. Dans le pont signal C, tous les arguments string pointent sur le même tampon (le dernier écrase les précédents, et un `assign` qui réalloue invalide les pointeurs déjà donnés).

**Repro :** `emit("alice", "hello world")` → le callback C reçoit `arg0 = "hello"` (longueur 5 lue dans le tampon de `arg1`) → **confirmé**.

**Correctif :** dans le pont signal, les `Variant` source vivent pendant tout le callback : pointer directement sur `asStringView()` sans copie. Pour `cysigyr_get_field` / `invoke` (résultat temporaire), fournir un tampon appelant ou une fonction `cysigyr_variant_release`, et documenter la durée de vie des chaînes dans `cysigyr_c.h` (aujourd'hui rien n'est dit).

### 1.3 Hot-reload — un registrar statique désenregistre le type d'un autre module
`include/cysigyr/reflect/TypeBuilder.h:692-708`

`StaticTypeRegistrar` ignore l'échec d'enregistrement (`.ignore()`), puis son destructeur appelle `unregisterType(typeId)` **sans vérifier le propriétaire**. Scénario hot-reload : la nouvelle DLL est chargée avant le déchargement de l'ancienne → l'enregistrement de la nouvelle échoue silencieusement (`AlreadyExists`) → l'ancienne se décharge et supprime le type → **le type disparaît**. Idem avec deux modules qui partagent un nom canonique. Même chose pour `StaticEnumRegistrar`.

**Repro :** type enregistré par le module B, supprimé par le destructeur du registrar du module A → **confirmé**.

**Correctif :** mémoriser `registered = status.ok()` et ne désenregistrer que dans ce cas ; mieux, ajouter `unregisterType(TypeId, ModuleId owner)` qui vérifie `moduleId`. Remonter l'échec (assert / log en debug) au lieu de `.ignore()`.

### 1.4 Confusion de type sur les accès directs `FieldMeta` / `MethodMeta` / `SignalMeta`
`include/cysigyr/reflect/FieldMeta.h:67-88`, `src/reflect/MethodMeta.cpp:22-48`, `SignalMeta.h:401-435`

`get / set / invoke / connectRaw / emit` vérifient seulement que la vue est non nulle, puis les thunks font `static_cast<T*>(instance.rawPtr())`. Le passage par `TypeRegistry` est correct (vue ajustée vers `declaringTypeId`), mais un runtime de script qui met en cache un `FieldMeta*` / `MethodMeta*` (ce que le contrat encourage) peut lire/écrire dans un objet d'un autre type.

**Repro :** `findField("v")->get(AnyView::from(objetDUnAutreType))` réussit → **confirmé**.

**Correctif :** une comparaison `u64` : `if (instance.typeId() != ownerTypeId) return InvalidArgument;` (pour les méthodes non statiques). Le chemin `TypeRegistry` continue de passer puisqu'il fournit déjà `declaringTypeId`.

### 1.5 `Variant::asAnyView / asAnyMutView` mentent sur `OwnedString`
`src/core/Variant.cpp:249, 268`

Pour `OwnedString`, la vue renvoyée porte `TypeId<std::string>` mais pointe sur des octets bruts (inline) ou sur un `HeapStringBox*`. Un `tryAs<std::string>()` sur cette vue donne un comportement indéfini.

**Repro :** `is<std::string>()` est vrai sur la vue → **confirmé**.

**Correctif :** renvoyer une vue vide pour `OwnedString` (ou un `TypeId` dédié, ex. `cysigyr.InlineString`). `StringView` est correct, `std::string_view` est bien stocké.

### 1.6 Export de schéma dépendant de la locale (JSON invalide, hash instable)
`src/schema/SchemaExporter.cpp:110-114`

`snprintf("%.17g")` suit la locale C. Si l'application appelle `setlocale(LC_ALL, "")` sur un poste français, on obtient `"min": 0,5` : JSON invalide et `schemaHash` différent selon la machine, ce qui casse le déterminisme promis. Par ailleurs `NaN` et `Inf` donnent `nan` / `inf`, également invalides en JSON.

**Repro :** sortie `"min": 0,5` sous locale française → **confirmé**.

**Correctif :** `std::to_chars` (indépendant de la locale, plus court en aller-retour), et `null` (ou une chaîne) pour les valeurs non finies.

### 1.7 `field<&Derived::membreHérité>` ne compile pas
`include/cysigyr/reflect/TypeBuilder.h:430-437`

Le `static_assert` annonce « Field pointer must belong to T or a base class of T », mais `safeMemberOffset<T, ValueT, MemberPtr>` attend `ValueT T::*`. Un `int Base::*` n'est pas convertible en argument template non-type → erreur C2672.

**Repro :** erreur de compilation confirmée sous MSVC.

**Correctif :** paramétrer sur `OwnerT` : `static_cast<const OwnerT&>(prototype).*MemberPtr` pour calculer l'offset depuis `T`.

### 1.8 Conversion implicite pointeur → `bool` dans `Variant`
`include/cysigyr/core/Variant.h:228`

`Variant v = &x;` (avec `x` de type `int`) choisit silencieusement `Variant(bool)`, sans aucun avertissement en `/W4`. **Confirmé** : kind = Bool. Les types `long` (Windows) et `long long` (Linux) sont en plus ambigus.

**Correctif :** `template <class T> Variant(T*) = delete;` (en gardant `const char*`), et un constructeur template contraint pour les entiers qui route vers la bonne largeur.

---

## 2. 🟠 Conception et robustesse

1. **Durée de vie des métadonnées vs threads** (`TypeRegistry.cpp:353-501`) : `findType`, `getField`, `invoke`, `allTypesSorted`… lâchent le verrou puis utilisent le `TypeMeta*` / `FieldMeta*` obtenu. Un `unregisterModule` concurrent provoque un use-after-free. « Thread-safe » ne vaut que pour la recherche. Soit documenter (« désenregistrement uniquement quand aucun dispatch n'est en cours »), soit stocker des `std::shared_ptr<const TypeMeta>`, ou un schéma par époque / RCU.
2. **`unregisterType`, `unregisterEnum` et `clear` ne notifient pas les listeners** (`TypeRegistry.cpp:97-105, 163`). Or le chemin `CYSIGYR_REFLECT` décharge via `unregisterType`, donc `ScriptHost` et les runtimes gardent des caches périmés.
3. **Risque de deadlock dans `ScriptHost`** (`ScriptHost.cpp:208-329`) : `tick`, `invokeExport`, `loadScript` et `onModuleUnregistered` appellent le runtime **sous `shared_lock`**. Un script qui rappelle `setLimits`, `addBreakpoint` ou `registerRuntime` (verrou exclusif) se bloque. Un `tick` qui déclenche un `unregisterModule` reprend le `shared_lock` récursivement, ce qui est interdit avec SRWLOCK sous Windows. Il faut copier les pointeurs sous verrou et appeler le runtime hors verrou.
4. **IDs de connexion de signal par DLL** (`SignalMeta.h:208`) : `nextSignalConnectionId()` est une fonction `inline` avec une variable `static` dans un header, donc chaque DLL Windows a son propre compteur. Deux DLL qui se connectent au même `Signal` peuvent obtenir le même id, et `disconnect(id)` retire alors le mauvais slot. À déplacer dans `Core` (exporté) ou passer à un compteur par `Signal`.
5. **`Variant` HeapObject et hot-reload** (`Variant.h:105-149`) : `heapOpsFor<T>()` est dupliqué par DLL. Un `Variant` créé dans une DLL rechargeable pointe vers le code de cette DLL : le détruire après le déchargement fait planter. Au passage, `==` entre deux DLL renvoie `false` (`ops` différents). À documenter comme invariant (aucun `Variant` HeapObject ne doit survivre au module), ou à centraliser.
6. **Prototypes statiques multiples** (`TypeBuilder.h:101-127, 441-444`) : chaque `field<>` crée **deux** `static const T` (offset + valeur par défaut), et chaque `base<>` un de plus. **Mesuré :** 6 constructions de `T` pour 3 champs. Ils sont construits à l'initialisation statique et détruits seulement à la sortie du processus, ce qui pose problème avec des constructeurs à effets de bord (allocation, enregistrement global, GPU). Un seul prototype par `TypeBuilder` suffit. Par ailleurs, `safeBaseOffset` sans constructeur par défaut fait un `static_cast` sur des octets bruts : UB, et plantage en cas d'héritage virtuel.
7. **ODR / ABI de la configuration** (`CMakeLists.txt:164-178`) : quand les options `CYSIGYR_WITH_*` sont à ON, rien n'est propagé. Un consommateur qui définit `CYSIGYR_WITH_EDITOR_META=0` en liant une lib compilée à 1 obtient une disposition de `TypeMeta` / `FieldMeta` différente, sans aucun diagnostic. Propager toujours les 4 définitions, et ajouter `#pragma detect_mismatch` (MSVC) ou un `inline namespace` dérivé de la configuration.
8. **ABI C** : aucune entrée n'est protégée contre les exceptions (`new CSignalBridge`, `std::string` de `exportJson`…) ; une exception qui traverse `extern "C"` est un UB → `try/catch` qui renvoie `CYSIGYR_ERR_INTERNAL`. Le champ `cysigyr_variant_kind_t kind` a une taille définie par l'implémentation : `uint32_t` est plus stable. Les types `Vec2f`, `Vec4f`, `Quatf`, `Uuid`, `InlinePod` et `HeapObject` deviennent silencieusement `VOID`.
9. **`ScriptHost` (divers)** : `shutdown()` vide `slots_`, ce qui réinitialise les générations (ABA : un ancien handle peut redevenir valide après un nouvel `initialize`). Un `initialize` qui échoue laisse un état à moitié initialisé, et `loadScript` ne vérifie pas `slot.initialized`. `runtimeNames()` renvoie des `string_view` qui pendent après `unregisterRuntime`.
10. **Diff de schéma incomplet** (`SchemaExporter.cpp:556-704`) : `size`, `alignment` et `baseTypeIds` sont capturés mais **jamais comparés**. Les `flags` et la `size` des champs, les flags `Static` / `Const` des méthodes et `isBitFlags` des enums ne sont pas comparés non plus. Des changements cassants passent inaperçus.

---

## 3. 🟡 Optimisations

| # | Où | Proposition |
| --- | --- | --- |
| O1 | `Types.h` `TypeId::of<T>()` | Une fonction `constexpr` **n'est pas garantie** d'être évaluée à la compilation hors contexte constant (`AnyView::is`, `tryGet`, `Variant::typeId()`). En Debug, le XXH64 peut s'exécuter à chaque appel. Utiliser une variable template `inline constexpr TypeId kTypeIdOf<T>` ou du `consteval`. |
| O2 | `TypeRegistry::getField/invoke` | Par appel : recherche dans la hash map, puis comparaison linéaire de chaînes, récursivement à chaque niveau d'héritage, sous verrou. Aplatir les membres hérités (avec leurs offsets) à l'enregistrement, indexer par `FieldId` / `MethodId`, et exposer `invoke(MethodId)` pour les runtimes. |
| O3 | `MethodMeta::invoke` | `std::array<Variant,16>` = 512 o initialisés à zéro, plus des copies (clone heap) de tous les args, même pour 1 seul défaut. Ne construire que `params.size()` éléments, sans recopier les args déjà fournis si possible. |
| O4 | `Variant::tryGet` (HeapObject) | Appel indirect `ops->payload` inutile une fois le `TypeId` vérifié : `static_cast<const VariantHeapBox<T>*>` direct. |
| O5 | `Signal::emitDynamic` | Le snapshot alloue au-delà de 16 listeners (contredit le « zero-alloc ») et recopie des slots de 40 o. La suppression différée (1.1) permet d'itérer par index sans snapshot. |
| O6 | `SchemaExporter::exportJson` | Le corps est construit 2 fois (compact pour le hash, puis pretty). Réutiliser le compact si `!prettyPrint`. `escapeJson` alloue une `std::string` par valeur : écrire directement dans `out_`. Le schéma `cysigyr_export_schema_json` (taille puis données) exporte tout 2 fois. |
| O7 | `SchemaExporter` | L'indentation du corps injecté via `raw()` est décalée d'un niveau en pretty-print (cosmétique). |
| O8 | `operator==` InlinePod | `memcmp` inclut les octets de padding copiés depuis la source : deux valeurs égales peuvent être jugées différentes. |
| O9 | `FieldId(u32)` | Seul constructeur d'ID non `explicit` : incohérent avec les autres et source de conversions implicites. |

---

## 4. Reproductions

Programme de repro (hors projet) : `repro.cpp`, compilé contre le code actuel avec MSVC Release :

```
[1] Signal: B invoked after its userData was destroyed by A: YES (BUG)
[2] C ABI string args: status=0 arg0='hello' arg1='hello world' -> BUG
[3] Counted default-constructed 6 times during registration of 3 fields (expected ~1)
[4] OwnedString AnyMutView typed as std::string over raw char storage: YES (BUG)
[5] Type owned by modB removed by another module's registrar dtor: YES (BUG)
[6] Schema JSON under French locale contains '"min": 0,5': YES (BUG)
[7] FieldMeta::get accepted an instance of the wrong type: YES (BUG)
Variant(&int) kind=1 (Bool=1)
field<&Derived::hp> (hp hérité) -> error C2672
```

Aucun des tests existants ne couvre ces cas. Je recommande de transformer ces repros en tests de régression au moment des correctifs.

## 5. Ordre de correction suggéré

1. 1.1 (UAF signaux), 1.2 (ABI C strings), 1.3 (hot-reload registrar), 1.4 (contrôle de type) : correctifs locaux et peu risqués.
2. 1.5 à 1.8, plus 2.2, 2.4 et 2.8.
3. Chantiers de conception : 2.1 (durée de vie des métadonnées), 2.3 (verrous `ScriptHost`), 2.7 (garde ABI de configuration).
4. Optimisations O1, O2 et O5 (les plus visibles sur les chemins chauds script).

---

## 6. Statut des correctifs (2026-12-03)

Tous les bugs, problèmes de conception et optimisations sont traités. Les repros du § 4 sont devenus des tests de régression dans `tests/AuditRegression.cpp` (22 tests, cible `cysigyr_audit_regression`).

Le programme de repro, relancé après correctifs :

```
[1] Signal: B invoked after its userData was destroyed by A: no
[2] C ABI string args: status=0 arg0='alice' arg1='hello world' -> ok
[3] Counted default-constructed 1 times during registration of 3 fields (expected ~1)
[4] OwnedString AnyMutView typed as std::string over raw char storage: no
[5] Type owned by modB removed by another module's registrar dtor: no
[6] Schema JSON under French locale contains '"min": 0,5': no
[7] FieldMeta::get accepted an instance of the wrong type: no
confirmed bugs: 0
Variant(int*) -> ne compile plus (constructeur supprimé) ; field<&Derived::hp> compile
```

### Bugs

| # | Statut | Correctif |
| --- | --- | --- |
| 1.1 | ✅ | `Signal` : `emitDepth_` + slots marqués morts (`callback = nullptr`) puis purgés, avec destruction des `userData`, quand l'émission la plus externe se termine. Itération par index sans snapshot. Les slots connectés pendant un `emit` ne sont appelés qu'à partir du suivant. `listenerCount()` ne compte que les slots vivants. |
| 1.2 | ✅ | Pont signal C : les chaînes pointent directement sur les `Variant` source (aucune copie). `get_field` / `invoke` utilisent un tampon de résultat par thread. Durées de vie documentées dans `cysigyr_c.h`. |
| 1.3 | ✅ | `StaticTypeRegistrar` / `StaticEnumRegistrar` mémorisent `registered`, consignent l'échec (`TypeRegistry::staticRegistrationFailures()`) et désenregistrent via `unregisterType(id, owner)` qui vérifie le module propriétaire. |
| 1.4 | ✅ | `FieldMeta::get/set`, `MethodMeta::invoke` (non statique) et `SignalMeta::connectRaw/disconnect/emit` rejettent une instance dont le `TypeId` diffère de `ownerTypeId`. |
| 1.5 | ✅ | `asAnyView` / `asAnyMutView` renvoient une vue vide pour `OwnedString`. |
| 1.6 | ✅ | `std::to_chars` (indépendant de la locale, aller-retour le plus court) ; NaN et Inf écrits `null`. |
| 1.7 | ✅ | Offsets et valeurs par défaut calculés via `prototype->*MemberPtr` : les membres d'une base non virtuelle fonctionnent. |
| 1.8 | ✅ | `Variant(T*)` et `Variant(M C::*)` supprimés (`const char*` et `char*` conservés). Les entiers non fixes (`long`, `long long`, …) sont routés vers la largeur fixe correspondante, avec le même `TypeId`. |

### Conception et robustesse

| # | Statut | Correctif |
| --- | --- | --- |
| 2.1 | ✅ | Le registre stocke des `shared_ptr<const TypeMeta/EnumMeta>`. Les résultats de recherche portent `declaringType` (keep-alive), et `getField` / `setField` / `invoke` gardent la métadonnée en vie pendant l'appel. Nouveaux `findTypeShared`, `findEnumShared`, `typesSnapshotSorted`, `enumsSnapshotSorted`. Les pointeurs bruts de `findType()` restent soumis à la règle « ne pas désenregistrer pendant leur usage » (documentée). |
| 2.2 | ✅ | Nouveau `IModuleLifecycleListener::onTypeUnregistered(TypeId, ModuleId)`, notifié hors verrou par `unregisterType` / `unregisterEnum`. Par défaut, il délègue à `onModuleUnregistered`. `clear()` notifie chaque module. |
| 2.3 | ✅ | `ScriptHost` : appels aux runtimes hors verrou (runtimes tenus par `shared_ptr`). Un `recursive_mutex` séparé protège limites, debug hook et breakpoints. Un runtime peut rappeler l'hôte depuis `tick` / `invokeExport` (test `Audit_2_3`). |
| 2.4 | ✅ | `nextSignalConnectionId()` est défini dans Core (`src/reflect/SignalMeta.cpp`) et exporté : un seul compteur pour toutes les DLL. |
| 2.5 | ✅ (documenté) | Invariant documenté dans `Variant.h` : un `Variant` HeapObject ne doit pas survivre au module qui l'a créé. `==` ne compare plus les pointeurs `ops`, donc l'égalité fonctionne entre DLL. |
| 2.6 | ✅ | Un seul prototype par `TypeBuilder` (alloué puis libéré à la fin de la construction, plus de `static`). Il n'y a plus de `static_cast` sur des octets bruts : `base<>` exige une base non virtuelle (concept `NonVirtualBaseOf`). |
| 2.7 | ✅ | `Config.h` (inclus par tous les headers) émet `#pragma detect_mismatch` sur les 3 options sous MSVC / clang-cl : une erreur LNK2038 nomme l'option fautive (vérifié avec un consommateur compilé en `CYSIGYR_WITH_EDITOR_META=0` contre un Core compilé à 1). Ailleurs, `cysigyr/core/AbiGuard.h` (inclus par `TypeRegistry.h`) fait référencer à chaque objet consommateur le symbole `cysigyr_abi_cfg_E?_S?_Z?`, que seul Core définit pour sa propre configuration : toute autre configuration donne une erreur d'édition de liens. |
| 2.8 | ✅ | Toutes les fonctions C sont `noexcept`, et celles qui allouent sont protégées par `try/catch` → `CYSIGYR_ERR_INTERNAL`. `kind` est un `int32_t`. Nouveaux kinds `VEC2F`, `VEC4F`, `QUATF` et `UUID`. |
| 2.9 | ✅ | `shutdown()` conserve les slots et incrémente les générations (plus d'ABA). `initialize` revient en arrière en cas d'échec. `loadScript` exige un runtime initialisé. `runtimeNames()` renvoie des `std::string`. Limites et breakpoints ne sont plus appliqués deux fois. |
| 2.10 | ✅ | Le diff compare taille, alignement et bases du type, taille et flags des champs (cassant si `ReadOnly` est ajouté), `Static` / `Const` des méthodes et `isBitFlags` des enums. |

### Optimisations

| # | Statut | Détail |
| --- | --- | --- |
| O1 | ✅ | `TypeId::of<T>()` lit la constante `detail::kTypeIdOf<T>` : évaluation garantie à la compilation. |
| O2 | ✅ | Index aplati par type, mis en cache dans `TypeRegistry` : membres propres et hérités (champs, méthodes, signaux) avec leur offset, indexés par hash de nom et par identifiant, plus la liste des ancêtres pour `computeBaseOffset` / `castToBase`. Il est construit à la première recherche et invalidé à chaque enregistrement ou désenregistrement de type, ce qui couvre une base enregistrée après sa dérivée et le hot-reload d'une base. Une recherche coûte un seul accès de table, quelle que soit la profondeur. `TypeMeta::fields` reste limité aux membres déclarés (modèle inchangé). Le cas d'une collision de hash entre deux noms distincts repasse par la recherche récursive. Ajouts : API par identifiant (`getField` / `setField(FieldId)`, `invoke` / `invokeConst(MethodId)`) et comparaison du hash avant la chaîne. Mesures ci-dessous. |
| O3 | ✅ | Sans défaut à compléter, appel direct sans copie. Sinon, seuls `params.size()` `Variant` sont construits dans un stockage brut, et les défauts manquants sont validés avant toute construction. |
| O4 | ✅ | `tryGet` HeapObject : `static_cast` direct vers `VariantHeapBox<T>` après vérification du `TypeId`. |
| O5 | ✅ | Plus de snapshot dans `emitDynamic` (voir 1.1). |
| O6 | ✅ | Corps compact construit une seule fois (réutilisé pour le hash), `escapeJson` écrit directement dans le tampon. `cysigyr_export_schema_json` ne sérialise plus le registre deux fois. Le JSON produit par l'appel « taille » est gardé par thread, étiqueté avec le registre et sa génération, puis réutilisé par l'appel « données » et libéré une fois copié. Il est régénéré si le registre a changé entre les deux, donc jamais périmé. Le protocole C ne change pas. Pour cela, `TypeRegistry::generation()` a été ajouté : une valeur unique dans le processus, qui change à chaque modification de l'ensemble enregistré. **Mesure** (schéma de 626 Ko, 301 types, MSVC Release) : 4,68 ms → 2,51 ms par paire d'appels (−46 %). |
| O7 | ✅ | Le corps pretty est indenté d'un niveau (`JsonWriter` avec profondeur initiale). |
| O8 | ✅ (documenté) | Comportement documenté : les types InlinePod avec padding doivent être initialisés à zéro pour que `==` soit fiable. |
| O9 | ✅ | `FieldId(u32)` est `explicit`. |

### Validation

`python scripts/validate.py` passe entièrement :

| Configuration | Résultat |
| --- | --- |
| MSVC statique, `/W4 /WX` | ✅ 12/12 tests, audit binaire des chaînes OK, consommateur `find_package` OK |
| MSVC DLL partagée | ✅ 13/13 tests, dont le registre partagé entre DLL, consommateur `find_package` OK |
| clang-cl ASan | ✅ 12/12 tests |
| `CYSIGYR_ENABLED=OFF` | ✅ 2/2 tests |
| clang (mode GNU, via `scripts/build.py`) | ✅ 12/12 tests, ce qui valide la variante « symbole » de la garde ABI |

### Mesures O2 (MSVC Release, moyenne de 3 passes, `cysigyr_measurements`)

Hiérarchie de 3 niveaux, 6 champs par niveau :

| Opération | Avant | Après | Gain |
| --- | --- | --- | --- |
| `getField` (membre propre, par nom) | 29,8 ns | 26,1 ns | −12 % |
| `getField` (2 bases plus haut, par nom) | 37,7 ns | 25,7 ns | −32 % |
| `getField` (2 bases plus haut, par id) | 29,6 ns | 24,1 ns | −19 % |
| `setField` (2 bases plus haut, par nom) | 33,6 ns | 20,9 ns | −38 % |
| `invokeConst` (2 bases plus haut, par nom) | 47,3 ns | 38,9 ns | −18 % |
| `invokeConst` (2 bases plus haut, par id) | 43,1 ns | 41,5 ns | ≈ |
| `castToBase` (2 niveaux) | 10,7 ns | 7,9 ns | −26 % |

Le reste du coût vient du verrou partagé, de la copie du `shared_ptr` qui garde la métadonnée en vie (2.1) et de l'appel lui-même. Aucune allocation sur le chemin chaud, une fois l'index construit.

### Changements d'API à noter pour les consommateurs

- `ScriptHost::runtimeNames()` renvoie `std::vector<std::string>`.
- `FieldId(u32)` est `explicit` : écrire `FieldId(1)` et non `= 1`.
- `Variant(T*)` ne compile plus : passer par `AnyView` ou par une valeur.
- `TypeBuilder::base<B>()` exige une base non virtuelle.
- `cysigyr_variant_t::kind` est un `int32_t`, et quatre nouveaux kinds existent.
- Nouveau callback virtuel `IModuleLifecycleListener::onTypeUnregistered` (implémentation par défaut fournie).
- Une configuration `CYSIGYR_WITH_*` incohérente entre Core et un consommateur produit désormais une erreur d'édition de liens.

## 7. Suivi : fiche Cyngine (2026-12-04)

La fiche de mise à jour du moteur (`CyngineCore/docs/libraries/handoff/CySigyr.md`) a modifié deux points
touchés par cet audit ; le détail est dans `VERSION.md` (Unreleased) et `docs/BuildManifest.md`.

- **1.3** : les enregistreurs statiques ne remplissent plus le registre avant `main`. Ils s'inscrivent dans une
  liste (`detail::StaticDeclaration`) et gardent leur état sous la forme `registeredIn` / `refusedBy` ;
  `Audit_1_3_RegistrarDoesNotRemoveForeignType` vérifie cette forme. La garantie de l'audit est conservée : une
  déclaration ne retire que le type qu'elle a inscrit, et seulement tant que son module le possède.
- **O3** (prototype par `TypeBuilder`) : le prototype sert désormais aussi au décalage de tout champ qui n'est pas
  derrière une base virtuelle, plus seulement pour les types « standard-layout ».
- Nouveau : le registre global n'est plus un singleton créé au premier appel ; `cysigyr_global_registry()` rend
  NULL tant que l'hôte n'en a pas installé un. Les tampons par fil de l'ABI C se libèrent par
  `cysigyr_release_thread_buffers()`.
