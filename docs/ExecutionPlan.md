# CyKive — Plan d'Architecture & Spécification Complète

> **Document de référence & brief d'implémentation** destiné à guider le développement complet de **CyKive** dans son dépôt dédié, aligné sur les standards d'ingénierie de **`CyDSP`**, **`Cyprisme`**, **`Cyveyl`** et **`Cyphys`**.

---

## 1. Vision & Positionnement dans l'écosystème Cyngine

**CyKive** est une librairie **C++20 standalone (licence MIT, zéro dépendance externe obligatoire)** combinant :
1. **Sérialisation ultra-rapide** (binaire compact / bulk POD, texte/JSON Git-friendly, BitStream & Delta-Diff réseau).
2. **Versioning longue durée ("éternel")** : capacité garantie de toujours relire les anciennes versions de fichiers/sauvegardes/scènes via évolution automatique par `FieldId`, conversions compatibles et chaîne de migrations explicites (`v1 → v2 → v3`).
3. **Réflexion C++20 légère** : une seule déclaration de schéma sert simultanément à la sérialisation, aux migrations, aux inspecteurs **`CyGameSDK` / `CyUI`**, à l'Undo/Redo et à l'exposition **`CyMCPSDK`**.

* **Socle fondamental tout en bas de la pyramide** :
  ```text
            CyKive (C++20 standalone, MIT — zéro dépendance)
           /     |        \            \
        CyECS  CyGameSDK  Cyveyl/Cyphys  CyDAW / CyTools / Syrnck
  ```
* **Cas d'usage clés** :
  * **`CyECS`** : scènes, Prefabs + overrides (via Delta), streaming de secteurs LWC, snapshots réseau & rollback.
  * **`CyGameSDK` / `CyUI`** : inspecteurs auto-générés par réflexion, Undo/Redo par delta, fichiers texte/JSON propres dans Git.
  * **Sauvegardes, presets & matériaux** : matériaux OpenPBR/Slabs de `Cyveyl`, états/replays `Cyphys`, sauvegardes joueurs qui restent lisibles pendant des années malgré l'évolution des structs.

---

## 2. Standards d'ingénierie (alignés sur `CyDSP` & `Cyprisme`)

* **Langage & Build** : CMake **3.24+**, **C++20**, bibliothèques statiques portables exportées via `find_package(CyKive CONFIG REQUIRED)`.
* **Plateformes cibles** : Windows x64, Linux x64, macOS (ARM64/x64), Android ARM64.
* **Zéro dépendance externe obligatoire** : tout le cœur (Binaire, Réflexion, Migrations, JSON, BitStream, XXH64) est écrit en C++20 pur (zéro téléchargement au configure CMake). Les codecs de compression (LZ4/Zstd) passent par une interface pluggable `ICompressionCodec` (optionnelle).
* **Déterminisme bit-à-bit** :
  * Même objet en mémoire → même flux binaire et même hash **XXH64** (maps triées par clé avant écriture, zéro padding non initialisé, NaN normalisés en NaN canonique en mode déterministe).
  * **Interdiction** de `-ffast-math` / `/fp:fast` et de `-march=native` global.
* **Sécurité mémoire & Anti-corruption** :
  * Aucun crash, aucun dépassement mémoire ni allocation explosive sur un fichier tronqué/corrompu (`ReadLimits` strictes : profondeur max, taille max de conteneur/chaîne, budget total d'allocation, vérification de bornes & checksum XXH64).
  * Gestion d'erreurs via `Status` / `Result<T>` avec chemin complet du champ en échec (ex. `world.entities[42].transform.pos`), sans exceptions obligatoires.
* **Validation opt-in** : `CYKIVE_BUILD_TESTS`, `CYKIVE_BUILD_MEASUREMENTS`, `CYKIVE_SANITIZE_ADDRESS` (OFF par défaut).
* **Licence** : MIT, Copyright © 2026 MrMybal CyberAlien.

---

## 3. Architecture des Cibles CMake & Arborescence

### 3.1 Cibles exportées
| Cible CMake | Rôle | Dépendances |
| --- | --- | --- |
| `CyKive::Core` | Réflexion C++20 (`TypeRegistry`), versioning & `MigrationRegistry`, format binaire `.cykive` ultra-rapide, `DynamicDocument` (self-describing), XXH64, `ReadLimits`. | Aucune (STL C++20) |
| `CyKive::Json` | Backend Texte / JSON déterministe Git-friendly + conversion sans perte `.cykive` ↔ JSON. | `CyKive::Core` |
| `CyKive::BitStream` | Backend BitStream au bit près, quantification (flottants, quaternions Smallest-Three) et **Delta-Diff** (Prefabs, Undo/Redo, Réseau/Rollback). | `CyKive::Core` |
| `CyKive::CyKive` | Cible complète regroupant `Core` + `Json` + `BitStream`. | — |
| `cykive_cli` *(opt-in)* | Outil CLI : `inspect`, `validate`, `to-json`, `to-bin`, `diff` (diff sémantique entre deux `.cykive`). | `CyKive::CyKive` |

### 3.2 Arborescence du dépôt
```text
CyKive/
├── CMakeLists.txt
├── CMakePresets.json
├── LICENSE
├── README.md
├── README.fr.md
├── VERSION.md
├── .clang-format
├── .gitignore
├── cmake/
│   ├── CyKiveConfig.cmake.in
│   ├── SimdTargets.cmake
│   └── toolchains/
├── docs/
│   ├── Architecture.md
│   ├── BinaryFormat.md                # Wire format .cykive, WireTypes, SchemaTable, XXH64
│   ├── VersioningAndMigrations.md     # FieldId, auto-evolution, chaînes v1->v2->vN
│   ├── ReflectionAndUi.md             # Guide d'intégration CyECS / CyGameSDK / CyUI / CyMCPSDK
│   ├── DeltaAndBitStream.md           # Prefabs overrides, Undo/Redo, Netcode
│   ├── ConsumerHandoff.md             # Contrat prêt à lire par CyECS / Cyngine
│   └── Validation.md
├── include/
│   └── cykive/
│       ├── CyKive.h                   # Umbrella header
│       ├── core/
│       │   ├── Arena.h                # Allocateur linéaire zéro-alloc pour lectures rapides
│       │   ├── Cpu.h                  # Détection & dispatch SIMD (bulk copy / varint / checksum)
│       │   ├── Endian.h               # Helpers little-endian stricts & NaN canonique
│       │   ├── Hash.h                 # XXH64 déterministe + TypeId hash 64-bit stable
│       │   ├── Limits.h               # ReadLimits (maxDepth, maxBytes, maxElements)
│       │   ├── Status.h               # ErrorCode, FieldPath, Result<T>
│       │   ├── Types.h                # TypeId, FieldId (uint16_t), FieldFlags, WireType
│       │   └── Version.h
│       ├── reflect/
│       │   ├── FieldMeta.h            # Nom, alias, valeur défaut, range min/max, tooltip, flags
│       │   ├── Schema.h               # TypeSchema<T>, builder déclaratif field<ID>(...)
│       │   ├── StlAdapters.h          # vector, array, span, string, optional, variant, map, ptr
│       │   └── TypeRegistry.h         # Introspection runtime (pour CyUI, JSON, polymorphisme, MCP)
│       ├── versioning/
│       │   ├── DynamicDocument.h      # Représentation générique (inspection/diff sans code C++)
│       │   ├── MigrationRegistry.h    # Chaînes v1 -> v2 -> v3 + détection cycles/trous
│       │   ├── SchemaTable.h          # Sérialisation/désérialisation du schéma embarqué
│       │   └── UnknownFields.h        # UnknownFieldsBag optionnel (round-trip forward-compat)
│       ├── binary/
│       │   ├── BinaryReader.h         # Lecture rapide, skip unknown, promotion auto de types
│       │   ├── BinaryWriter.h         # Écriture déterministe, bulk POD spans, checksum XXH64
│       │   ├── Compression.h          # Interface pluggable ICompressionCodec (blocs optionnels)
│       │   └── WireFormat.h           # En-tête .cykive, varint zigzag, bulk POD tags
│       ├── json/
│       │   ├── JsonReader.h           # Parseur JSON strict (+ option JSONC), support alias champs
│       │   ├── JsonWriter.h           # Écriture déterministe (clés triées, indentation propre)
│       │   └── Convert.h              # Conversion directe .cykive <-> JSON
│       └── bitstream/
│           ├── BitReader.h            # Lecture bit-exact, déquantification floats/quaternions
│           ├── BitWriter.h            # Écriture bit-exact, Smallest-Three quaternions
│           └── DeltaCodec.h           # writeDelta(baseline, current) / applyDelta(...)
├── src/
│   ├── core/
│   ├── reflect/
│   ├── versioning/
│   ├── binary/
│   ├── json/
│   ├── bitstream/
│   └── simd/                          # Accélération optionnelle bulk/checksum (Scalar, Avx2, Neon)
├── cli/
│   └── main.cpp
├── examples/
│   ├── BasicSerialization.cpp
│   ├── SchemaEvolutionAndMigration.cpp
│   ├── InspectorReflectionDemo.cpp
│   └── DeltaPrefabAndNetcode.cpp
├── tests/
│   ├── Contracts.cpp                  # WireFormat, tailles, endianness, TypeId stables
│   ├── ReflectionRegression.cpp       # Tous types STL, variants, polymorphisme, TypeRegistry
│   ├── BinaryRegression.cpp           # Round-trip, bulk POD, déterminisme bit-à-bit, Arena
│   ├── VersioningRegression.cpp       # Fixtures binaires GELÉES v1/v2/v3 -> v4, forward-compat
│   ├── JsonAndConvertRegression.cpp   # JSON round-trip, alias champs, .cykive <-> JSON
│   ├── BitStreamDeltaRegression.cpp   # Quantification, Smallest-Three, Delta-Diff, Prefabs
│   ├── SecurityFuzzRegression.cpp     # Troncatures, corruption aléatoire, bombes OOM, cycles
│   └── Measurements.cpp               # Débit GB/s (bulk POD), structs/sec, ratio delta
├── scripts/
│   ├── build.py
│   ├── validate.py
│   ├── verify_simd.py
│   └── build_android.py
└── third_party/
    └── manifest.json                  # Vide par défaut (zéro dépendance cœur)
```

---

## 4. Spécifications Techniques Clés

### 4.1 Déclaration de Schéma Unique & Réflexion C++20
Aucune macro intrusive obligatoire : une seule description déclare à la fois le schéma de sérialisation, le versioning et les métadonnées d'éditeur.
```cpp
namespace cykive {
template <>
struct TypeSchema<Transform> {
    static constexpr std::string_view kTypeName = "cyngine.Transform";
    static constexpr uint32_t kVersion = 2;

    static void describe(auto& s) {
        s.template field<1>("position", &Transform::position)
            .defaultValue(Double3{0.0, 0.0, 0.0})
            .alias("pos");
        s.template field<2>("rotation", &Transform::rotation)
            .defaultValue(Quat::identity());
        s.template field<3>("scale", &Transform::scale)
            .defaultValue(Float3{1.0f, 1.0f, 1.0f})
            .range(0.001f, 10000.0f);
    }
};
} // namespace cykive
```
* **`TypeId`** : hash 64-bit déterministe de `kTypeName` (indépendant du compilateur et de l'OS).
* **`FieldId` (`uint16_t`)** : identifiant numérique permanent qui permet de renommer un champ sans jamais casser un vieux fichier binaire.
* **`TypeRegistry`** : expose les champs dynamiquement au runtime (type, offset/getter/setter, nom, catégorie, range, flags) pour **`CyUI` / `CyGameSDK`** et **`CyMCPSDK`**.

### 4.2 Versioning "Éternel" sur 3 Niveaux
1. **Évolution automatique (zéro code de migration)** :
   * **Champ ajouté** → initialisé à sa `defaultValue` lors de la lecture d'un ancien fichier.
   * **Champ supprimé / déprécié** → sauté proprement via son `WireType` + longueur (`skipUnknownField`), ou conservé dans un `UnknownFieldsBag` optionnel (pour permettre à une vieille app de ré-enregistrer un fichier récent sans perdre les nouveaux champs !).
   * **Changement de type compatible** → conversion transparente à la lecture (`float` ↔ `double` pour LWC, `int8/16/32` → `int64`, `uint8/16/32` → `uint64`, `enum` ↔ entier).
2. **Chaîne de migrations explicites (`MigrationRegistry`)** :
   * Pour les refontes structurelles *(ex. v1 stockait `Vec3 eulerDeg`, v2 stocke `Quat rotation`, v3 passe `position` de `float3` à `double3` + `SectorCoord`)* :
   * On enregistre les anciens schémas historiques (`Transform_v1`, `Transform_v2`) et les fonctions `v1 → v2`, `v2 → v3`.
   * Lorsqu'un fichier en `v1` est chargé par un moteur en `v3`, `CyKive` exécute automatiquement la chaîne complète `read(v1) → migrate(1→2) → migrate(2→3)` jusqu'à la struct courante.
   * Vérification au démarrage : détection automatique des trous ou cycles dans le graphe de migrations.
3. **Mode Self-Describing (`SchemaTable` + `DynamicDocument`)** :
   * Option `WriteOptions::embedSchema = true` : inclut la définition compacte des types/champs utilisés dans l'en-tête du fichier `.cykive`.
   * Permet à `cykive_cli` ou à l'éditeur d'inspecter, de convertir en JSON ou de faire un **diff sémantique** entre deux versions d'un fichier binaire sans même connaître les classes C++.

### 4.3 Format Binaire `.cykive` Ultra-Rapide
* **En-tête 32 octets fixe (little-endian)** :
  * `magic[8] = {'C','Y','K','I','V','E','\0','\x01'}`
  * `headerFlags` (`EmbeddedSchema`, `CompressedBlocks`, `Deterministic`, `HasChecksum`)
  * `rootTypeId` (`uint64_t`), `rootSchemaVersion` (`uint32_t`)
  * `payloadSize` (`uint64_t`), `checksumXxh64` (`uint64_t`)
* **WireTypes compacts** :
  * `VarInt` (signed zigzag / unsigned LEB128), `Fixed32` (`float`/`int32`), `Fixed64` (`double`/`int64`), `Bytes/String` (len + raw bytes), `Struct` (schemaVersion + fieldCount + `[FieldId, WireType, payload]`), `Sequence`, **`BulkPodArray`** (elemWireType + count + bloc contigu copié en un seul `memcpy` à vitesse RAM !).
* **Zéro allocation sur le hot path** : support d'un `Arena` / buffer préalloué pour désérialiser des milliers d'objets sans appel à `malloc`.

### 4.4 Backends Texte/JSON & BitStream/Delta
* **JSON (`CyKive::Json`)** :
  * Écrit les noms lisibles des champs + `__type` / `__version` optionnels, clés triées (Git-friendly).
  * Reconnaît les `.alias(...)` déclarés sur les champs pour garder la compatibilité ascendante même sur des fichiers JSON anciens !
  * Conversion sans perte `.cykive` ↔ `.json` via `cykive::convertBinaryToJson` / `convertJsonToBinary`.
* **BitStream & Delta (`CyKive::BitStream`)** :
  * Bit-packing exact : `writeBits(val, n)`, `writeRangedInt(val, min, max)`, `writeQuantizedFloat(val, min, max, bits)`, `writeUnitQuatSmallestThree(q, bitsPerComp)`.
  * **`DeltaCodec`** : compare un objet `current` à une `baseline` champ par champ via le schéma → écrit un bitmask compact suivi **uniquement des champs modifiés** (récursivement sur les sous-structs et tableaux).
  * Utilisations directes : **Prefabs `CyECS` avec overrides**, pile **Undo/Redo** légère dans `CyGameSDK`, et **snapshots delta multijoueur** !

### 4.5 Sécurité & Anti-Corruption
* Toute lecture reçoit un `ReadLimits` (défauts sûrs : `maxDepth = 64`, `maxSequenceElements = 10'000'000`, `maxTotalAllocationBytes = 256 MiB`).
* Validation de la taille restante dans le buffer **avant** toute allocation de `std::vector` / `std::string` (bloque immédiatement les bombes OOM où un fichier de 20 octets prétend contenir 2 milliards d'éléments).

---

## 5. Feuille de Route par Jalons (Exécution Séquentielle)

Chaque jalon doit compiler sans warnings critiques (`/W4` / `-Wall -Wextra`) et passer tous ses tests avant d'entamer le suivant.

### Jalon 0 — Socle Projet, CMake, Hash XXH64 & Allocateur
* [ ] Initialiser le dépôt (`LICENSE` MIT © 2026 MrMybal CyberAlien, `CMakeLists.txt`, `CMakePresets.json`, export `CyKiveConfig.cmake`, `SimdTargets.cmake`).
* [ ] Implémenter `core/Version.h`, `core/Types.h`, `core/Status.h` (avec `FieldPath`), `core/Limits.h`, `core/Endian.h`, `core/Hash.h` (XXH64 vérifié sur vecteurs de test officiels + `typeIdFromName`), `core/Arena.h`, `core/Cpu.h`.
* **Validation** : `Contracts.cpp` (vecteurs de test XXH64, endianness, stabilité `TypeId`, ABI).

### Jalon 1 — Réflexion C++20 & `TypeRegistry`
* [ ] Implémenter `reflect/FieldMeta.h`, `reflect/Schema.h` (`TypeSchema<T>`, `field<ID>`, defaults, aliases, ranges, flags), `reflect/StlAdapters.h` (primitifs, enums, strings, vecteurs, arrays, spans, optionals, variants, maps déterministes, pointeurs polymorphes).
* [ ] Implémenter `reflect/TypeRegistry.h` (enregistrement runtime, itération dynamique des champs pour UI/inspecteurs, instanciation polymorphe par `TypeId`).
* **Validation** : `ReflectionRegression.cpp` (introspection dynamique lecture/écriture de champs sans connaître la struct à la compilation, tous conteneurs STL & polymorphisme).

### Jalon 2 — Backend Binaire `.cykive` & Évolution Automatique
* [ ] Implémenter `binary/WireFormat.h`, `binary/BinaryWriter.h`, `binary/BinaryReader.h`, `binary/Compression.h` (`ICompressionCodec`), `versioning/UnknownFields.h`.
* [ ] Implémenter le chemin rapide **`BulkPodArray`** (tableaux contigus `memcpy`), le tri déterministe des maps, le skip des `FieldId` inconnus, `UnknownFieldsBag`, et la promotion automatique de types (`float↔double`, `int32→int64`, etc.).
* **Validation** : `BinaryRegression.cpp` (round-trip complet, déterminisme bit-à-bit, zéro alloc avec `Arena`, lecture d'anciens flux avec champs manquants/supprimés/promus).

### Jalon 3 — Versioning Longue Durée, Migrations Chaînées & Self-Describing
* [ ] Implémenter `versioning/MigrationRegistry.h` (chaînes `v1 → v2 → v3 → vN`, détection cycles/trous, support des types imbriqués versionnés indépendamment).
* [ ] Implémenter `versioning/SchemaTable.h` et `versioning/DynamicDocument.h` (lecture et inspection d'un `.cykive` embarquant son schéma sans les structs C++).
* **Validation** : `VersioningRegression.cpp` avec **fixtures binaires gelées en octets hexadécimaux** (`v1`, `v2`, `v3`) migrées automatiquement vers `v4`, plus test de round-trip forward-compatible via `UnknownFieldsBag`.

### Jalon 4 — Backend Texte/JSON, Conversions & CLI
* [ ] Implémenter `json/JsonWriter.h` (déterministe, clés triées, propre pour Git) et `json/JsonReader.h` (strict + mode JSONC, support des `.alias(...)` de champs, migrations automatiques sur JSON aussi !).
* [ ] Implémenter `json/Convert.h` (conversion `.cykive` ↔ JSON via schéma ou `DynamicDocument`).
* [ ] Implémenter `cli/main.cpp` (`inspect`, `validate`, `to-json`, `to-bin`, `diff` sémantique entre 2 fichiers `.cykive`).
* **Validation** : `JsonAndConvertRegression.cpp` (round-trip Binaire → JSON → Binaire identique, migration d'un vieux JSON v1 vers v4, diff CLI).

### Jalon 5 — Backend BitStream, Quantification & Delta-Diff
* [ ] Implémenter `bitstream/BitWriter.h` & `bitstream/BitReader.h` (packing bit-exact, `rangedInt`, `quantizedFloat`, quaternions *Smallest-Three*).
* [ ] Implémenter `bitstream/DeltaCodec.h` (`writeDelta` / `applyDelta` récursif sur structs/conteneurs, compatible Binaire et BitStream — utilisable directement pour Prefabs `CyECS`, Undo/Redo et snapshots réseau).
* **Validation** : `BitStreamDeltaRegression.cpp` (précision des quaternions Smallest-Three, application de deltas chaînés, test Prefab base + overrides).

### Jalon 6 — Hardening Sécurité/Fuzz, Benchmarks, Scripts & Handoff `CyECS`
* [ ] Implémenter `tests/SecurityFuzzRegression.cpp` (tests systématiques de troncature à chaque octet, bit-flips aléatoires, bombes de taille de vecteur, profondeur infinie, checksums invalides → 0 crash / 0 fuite sous ASan/UBSan).
* [ ] Implémenter `tests/Measurements.cpp` (débit Bulk POD en GB/s, structs versionnées/sec, temps de migration, ratio de compression Delta).
* [ ] Créer `scripts/build.py`, `scripts/validate.py`, `scripts/verify_simd.py`, `scripts/build_android.py`, les 4 exemples dans `examples/` et `docs/ConsumerHandoff.md` (prêt pour **`CyECS`**).

---

## 6. Consignes Opérationnelles pour l'Agent d'Implémentation

1. **Zéro dépendance externe** : ne pas ajouter `nlohmann/json`, `protobuf`, `flatbuffers` ou `boost`. Tout le cœur `CyKive` est autonome en C++20 pur.
2. **Stabilité des formats avant tout** : ne jamais utiliser `typeid(T).name()`, l'ordre de hachage de `std::unordered_map`, ni la représentation mémoire brute d'une struct avec padding pour le flux versionné.
3. **Tests de régression sur octets gelés** : le Jalon 3 doit contenir de vrais tableaux `static constexpr uint8_t kFixtureV1[]` représentant des fichiers historiques figés afin de prouver mathématiquement qu'une évolution future ne casse jamais la rétrocompatibilité.
4. **Sécurité systématique** : chaque lecture de taille/longueur dans `BinaryReader`, `JsonReader` et `BitReader` doit passer par `ReadLimits` avant toute allocation.
5. **Avancer jalon par jalon** : compiler, exécuter `Contracts` + `Regression` (et ASan/UBSan sur le Jalon 6) avant d'ouvrir le jalon suivant.
