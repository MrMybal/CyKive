# CyKive 0.5.0

[English](VERSION.md)

**Statut :** en développement · **Distribution :** sources · **C++ :** C++20 · **Licence :** [MIT](LICENSE).

## Implémentation initiale

- Sérialisation binaire, évolution des schémas, conservation des champs inconnus et migrations explicites chaînées.
- JSON/JSONC, conversions typées et dynamiques, réflexion à l'exécution, flux de bits et deltas récursifs.
- CLI et exemples optionnels, avec cibles CMake exportées.
- Manuel anglais/français généré avec **CyDoc 0.2.0**, distinct de la version **CyKive 0.5.0** du produit.

Le format binaire est en version **1**, avec les octets magiques `CYKIVE\0\x01`. Il est indépendant de la version de la bibliothèque et du `TypeSchema<T>::kVersion` de chaque application. Gardez stables les noms des types persistants et les identifiants des champs.

## 0.5.0 : CySkalyr 0.12, schéma de `Vec3A` (lot 2)

- `<cykive/reflect/CySkalyrAdapters.h>` donne un schéma à `cyskalyr::Vec3A`, le vecteur en registre de CySkalyr 0.12 (16 octets, nom stable `CySkalyr.Vec3A` fixé par CySkalyr) : champs 1 `x`, 2 `y`, 3 `z` (f32), version 1, le contenu d'un `Vec3` sous son propre nom. Son quatrième flottant, `padding`, n'est pas une composante : il n'est jamais écrit, et la lecture le laisse tel quel (0 dans une nouvelle valeur, le `padding` de `Vec3A{}`). La garde de disposition nomme les quatre membres.
- Le schéma n'existe qu'avec un CySkalyr qui a le type : `CYKIVE_CYSKALYR_HAS_VEC3A` vaut 1 quand `<cyskalyr/linear/Vec3A.h>` est trouvé, 0 sinon. Le paquet accepte toujours CySkalyr 0.9 ou toute 0.x ultérieure, avec les 43 schémas de la 0.4.
- `Vec3Wide` et `Mat3Wide` (quatre voies pour le calcul) n'ont pas de nom stable dans CySkalyr et ne reçoivent pas de schéma.
- Validé avec CySokl 0.3.1 et CySkalyr 0.12.0 ; les 43 documents existants gardent leurs octets figés.

## 0.4.1 : conditions de construction de Cyngine, CyInsightLib 0.1.1

- Validé avec CySokl 0.3.1, CySkalyr 0.11.1 et CyInsightLib 0.1.1, avec les mêmes octets figés. Le format, l'API et les schémas CySkalyr sont inchangés.
- Le suivi optionnel épingle CyInsightLib 0.1.1 (`find_package` / `find_dependency(CyInsightLib 0.1.1)`, révision `bc844721f2c1be0d037cc506be4f7d0d921329a4` lorsqu'il est récupéré).
- `CYKIVE_CYNGINE_STRICT` et `CYKIVE_CYNGINE_TIER` (Debug, Development, Test, Shipping) reproduisent les options de compilation et les paliers du moteur Cyngine ; `python scripts/validate_cyngine.py` construit CySokl, CySkalyr et CyKive avec le Clang 23.1.7 du moteur pour chaque palier, sous Windows et Linux. Voir `docs/BuildManifest.md`.
- Aucune contraction flottante sous Clang (`-ffp-contract=off`) ; clang-cl ne reçoit plus `/fp:precise`, que Clang 23 refuse à côté.
- Sans les cibles CMake de CyKive, `CYKIVE_TRACE_ENABLED` suit `CYINSIGHTLIB_ENABLED`, et `CYKIVE_HAS_AVX2_TU` / `CYKIVE_HAS_NEON_TU` sont déduits de l'architecture.
- Correctif : une construction Windows avec suivi copie le runtime partagé CyInsightLib à côté des exécutables une seule fois, par une cible ; une copie après chaque édition de liens laissait des éditions de liens parallèles écrire la même DLL en même temps et échouer (« Permission denied »).
- Correctif : une construction avec suivi sous Clang avec `-Wpedantic` (Linux) n'échoue plus sur le `__COUNTER__` des macros de CyInsightLib (extension C2y dans Clang 23) : les cibles de CyKive reçoivent `-Wno-c2y-extensions` quand le compilateur le connaît.

## 0.4.0 : schémas CySkalyr, lot 1

- `<cykive/reflect/CySkalyrAdapters.h>` contient désormais 43 schémas canoniques : le lot 0 et les 40 types du lot 1, soit `Vec2/3/4` avec leurs variantes `D` et `I`, `Quat`, `Rotator`, `Transform`, `DTransform`, `RigidTransform`, `DRigidTransform`, `WorldRigidTransform`, `Mat3`, `Mat4` et `Mat3x4` avec leurs jumeaux `D` (rangement mémoire, jamais transposé), `Aabb`, `Sphere`, `Plane`, `Ray`, `Segment`, `Capsule`, `Obb` et `Triangle` avec leurs jumeaux `D`, `Color`, `Color8` et `Hsv`. Les types CySkalyr qu'ils contiennent sont des structs imbriquées. Les octets du lot 0 sont inchangés.
- Chaque schéma vérifie à la compilation que CySkalyr épingle toujours le nom stable et que le type a exactement les membres décrits, dans l'ordre et avec leurs types : un changement dans CySkalyr arrête la compilation au lieu de changer le format.
- Exige CySkalyr 0.9 (`find_dependency(CySkalyr 0.9)` ; toute 0.x ultérieure est acceptée). Validé avec CySkalyr 0.9.0 et 0.10.0 (la garde compile sans modification) sous MSVC (Release ; Debug + ASan contre CySokl et CySkalyr compilés depuis leur dernier commit), Clang (Windows, Linux), GCC 13 (Release, ASan + UBSan), le build portable et sur un Meta Quest 3.
- `docs/ConsumerHandoff.md`, section 3.7 : chaque schéma, sa taille, et ce que la lecture ne fait pas (les invariants ne sont pas vérifiés ; un NaN revient canonique en binaire déterministe et en JSON ; un f32 s'écrit en JSON avec sa valeur exacte en double).
- Correctif : lire en JSON une struct dont un membre est sur-aligné (`alignas(16)`, comme `Vec4` / `Quat` de CySkalyr) ne déclenche plus l'avertissement MSVC C4324 en `/W4 /WX`.

## 0.3.0 : adaptateur de schémas CySkalyr

- Cible optionnelle `CyKive::CySkalyr` (`CYKIVE_WITH_CYSKALYR=ON`) : `<cykive/reflect/CySkalyrAdapters.h>` contient les spécialisations canoniques de `cykive::TypeSchema` pour les types mathématiques de CySkalyr 0.6, les seules autorisées dans Cyngine. Lot 0 : `CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord` (version 1 ; noms tirés de `cysokl::typeName<T>()` ; valeurs par défaut tirées de `T{}` ; pleine précision, sans conversion d'unités ni de repère). Voir `docs/ConsumerHandoff.md`, section 3.7.
- Le paquet installé exporte l'adaptateur et appelle `find_dependency(CySkalyr 0.6)` uniquement s'il a été construit avec l'option ; un CyKive construit sans elle ne demande ni ne cherche CySkalyr. `scripts/install_prefixes.py` installe l'adaptateur dans `build/install`, `install-shared`, `install-linux`, `install-linux-shared` et `install-android-arm64-v8a`.
- Validé avec MSVC (Release, Debug + ASan contre CySokl et CySkalyr compilés depuis leur dernier commit), Clang (Windows, Linux), GCC 13 (Release, ASan + UBSan), le build portable (MSVC, GCC, Clang) et sur un Meta Quest 3, avec les mêmes octets figés partout.

## 0.2.0 : performances à l'exécution et durcissement

- Le writer binaire encode en une seule passe et produit les mêmes octets qu'avant. Un `BinaryWriter` réutilisé avec `writeDocumentTo` n'alloue plus en régime établi. Sur une sauvegarde de 10 000 entités, l'écriture est environ 8 fois plus rapide et la lecture environ 5 fois. La lecture d'une struct n'alloue que pour ses propres conteneurs.
- Les deltas sont compactés au bit près, avec un en-tête d'empreinte de 32 bits. Ils ajoutent les paquets groupés (`writeDeltaHeader`/`writeDeltaBody`), la quantification facultative à partir de `.range()` et `DeltaValueCodec<T>`. Les entiers sont envoyés par rapport à la base ; les chaînes et buffers d'octets sous forme d'éditions préfixe/suffixe ; les séquences, maps, optionals, variants et pointeurs non polymorphes sous forme de deltas imbriqués élément par élément. Une base différente donne `DeltaIncompatible`. **Le format des deltas a changé** : les deltas des versions précédentes ne peuvent pas être appliqués. Le format des fichiers `.cykive` ne change pas.
- Le JSON typé passe en flux : l'écriture ne construit plus d'arbre `JsonValue` (environ 16 fois plus rapide, sans allocation par entité) et la lecture décode directement dans la cible (environ 9 fois plus rapide). La sortie et l'acceptation ou le rejet sont identiques octet pour octet au chemin par arbre. Les nœuds de `DynamicDocument` viennent d'un pool (7 allocations par entité au lieu de 34).
- Le décodage, plus strict, rejette :
  - les octets résiduels dans les blocs imbriqués ;
  - les identifiants de champ et les clés de map en double ;
  - le FieldId 0 ;
  - les versions de schéma au-delà de 32 bits ;
  - les séquences d'éléments `Null` ;
  - l'UTF-8 invalide en JSON ;
  - le JSON dynamique dont les types binaires des enfants contredisent leur conteneur.
- Les types qui partagent un `kTypeName` (versions historiques) ont chacun leur entrée de réflexion. `setField` contrôle les plages de valeurs. Effacer le bit `HasChecksum` ne désactive plus la vérification.
- Les champs `std::string_view` et `std::span<const uint8_t>` sont lus sans copie depuis les documents non compressés.
- Cibles optionnelles `CyKive::Lz4` (identifiant `LZ42`, avec son propre XXH64 du contenu) et `CyKive::Zstd` (`ZST2`, somme de contrôle de trame exigée, décompression en flux) : `CYKIVE_WITH_LZ4`, `CYKIVE_WITH_ZSTD`.
- `cykive::net::SnapshotHistory` pour un netcode à bases acquittées : les entités gardent un identifiant stable, donc les apparitions et disparitions ne forcent pas de snapshot complet. Les ticks peuvent boucler (arithmétique des numéros de série) et le décodage en régime établi n'alloue pas.
- Outillage : un fuzzer de propriétés dans CTest, une cible libFuzzer (`CYKIVE_BUILD_LIBFUZZER`), un benchmark de jeu (`CYKIVE_BUILD_BENCHMARKS`), un test de budgets d'allocation et `scripts/ci.py`. Ce script lance la matrice locale : MSVC, ASan, Clang, un build portable (`CYKIVE_FORCE_PORTABLE_ENDIAN`, qui exécute les chemins octet par octet du big-endian), GCC sous WSL, build Android NDK, fuzzing et vérification de l'installation.

## Limites

- Cet arbre de sources ne fournit pas de paquets précompilés par plateforme. Les préréglages de compilation et le script Android ne prouvent pas une compatibilité avec toutes les cibles.
- La compression utilise `ICompressionCodec`. Les adaptateurs LZ4/Zstd optionnels nécessitent les bibliothèques, qui ne sont pas livrées. Ils ont été validés sous Linux (GCC) et Windows (MSVC, Clang).
- Android arm64 a été validé sur un Meta Quest 3 (Android 14, NEON). L'ordre big-endian n'est couvert que par le build portable ; aucun processeur ni émulateur big-endian n'a été exécuté.
- Le JSON typé écrit les flottants non finis sous forme de `null`. Utilisez la conversion dynamique du format pour préserver les informations de type binaire ; un JSON quelconque n'est pas nécessairement un document CyKive.
- Les deltas nécessitent un type, un schéma et une base compatibles ; ils ne remplacent pas les migrations de schéma.
- Les limites de lecture s'appliquent au décodage. La CLI charge son fichier d'entrée en mémoire avant le décodage.
- XXH64 détecte les altérations accidentelles ; il n'authentifie pas les documents.

Les bugs confirmés sont suivis dans les [issues GitHub](https://github.com/MrMybal/CyKive/issues) ; ce fichier n'en fournit pas un inventaire détaillé.
