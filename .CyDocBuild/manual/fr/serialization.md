---
id: serialization
title: Documents binaires et JSON
description: Choisir une représentation, configurer le décodage et préserver les informations du format.
section: Manuel
parent: overview
order: 20
sourceRevision: 3
---

## Choisir une représentation {#formats}

| Besoin | Point d'entrée | Résultat |
| --- | --- | --- |
| Persistance typée compacte | `BinaryWriter::writeDocument<T>` | Octets `.cykive` |
| Données typées éditables | `JsonWriter::writeToString<T>` | Texte JSON avec métadonnées de type par défaut |
| Lecture typée binaire / JSON | `BinaryReader::readDocument<T>` / `JsonReader::readFromString<T>` | `Result<T>` |
| Inspection sans schémas C++ | `DynamicDocument::readFromBytes` | Arbre représentant le format binaire |
| Préservation du format binaire en JSON | `convertDynamicBinaryToJson` | JSON dynamique structuré, distinct du JSON applicatif ordinaire |

Les fonctions typées `convertBinaryToJson<T>` et `convertJsonToBinary<T>` utilisent votre schéma. Le JSON typé transforme les flottants non finis en `null` ; il ne représente donc pas sans perte toutes les valeurs binaires. La conversion dynamique préserve l'arbre du format, y compris les métadonnées des types et des champs.

## Configurer l'écriture et la lecture {#options}

```cpp
cykive::WriteOptions write;
write.embedSchema = true;
auto bytes = cykive::BinaryWriter::writeDocument(value, write);

cykive::ReadOptions read;
read.limits.maxTotalAllocationBytes = 32ULL * 1024 * 1024;
read.limits.maxDepth = 32;
auto restored = cykive::BinaryReader::readDocument<MyType>(bytes.value(), read);
```

Vérifiez `bytes` avant la lecture, puis `restored` avant d'utiliser sa valeur. Par défaut, l'encodage déterministe et les checksums sont actifs ; les schémas embarqués sont désactivés. L'encodage déterministe trie les entrées des maps et normalise les NaN binaires.

Les valeurs par défaut de `ReadLimits` sont une profondeur de 64, 10 000 000 éléments de séquence, 64 Mio par chaîne et un budget d'allocation de 256 Mio. Choisissez des limites inférieures adaptées à votre application. Les limites du décodage ne bornent pas le chargement des fichiers effectué par votre couche d'entrées/sorties.

`ReadLimits::requireChecksum` rejette les documents écrits sans checksum. Un document dont l'indicateur `HasChecksum` est effacé doit avoir un champ de checksum nul. Effacer ce seul bit de l'en-tête ne peut donc plus désactiver la vérification. `WriteOptions::maxDepth` (64) limite l'imbrication à l'écriture : un graphe de `shared_ptr` très profond ou cyclique renvoie `DepthLimitExceeded` au lieu de faire déborder la pile.

Pour sauvegarder à chaque frame sans allouer, conservez un `BinaryWriter` et un vecteur de sortie. `writeDocumentTo` réutilise les deux et, une fois leurs buffers agrandis, n'alloue plus :

```cpp
cykive::BinaryWriter writer(write);
std::vector<uint8_t> frame;
auto st = writer.writeDocumentTo(frame, value); // mêmes octets que writeDocument(value, write)
```

## Champs sans copie et sauvegardes en arrière-plan {#runtime}

Un champ `std::string_view`, ou `std::span<const uint8_t>` (écrit sous forme de BulkPodArray U8), est lu sans copie : il pointe dans le buffer passé à `readDocument`. Gardez ce buffer vivant et inchangé tant que l'objet est utilisé. Un document compressé est décodé dans un buffer temporaire ; ces champs renvoient donc `InvalidArgument` dans ce cas. Ces types de vue sont réservés aux documents binaires ; utilisez `std::string` ou `std::vector` pour le JSON, la réflexion et les deltas.

Chaque `BinaryWriter` et `BinaryReader` est indépendant, et l'enregistrement des types est sûr entre threads. Pour sauvegarder sans bloquer une frame, copiez l'état sur le thread de jeu, puis encodez-le et écrivez-le sur un thread de travail qui garde son propre writer. Pour un grand monde, écrivez un document par région ou par chunk plutôt qu'un seul fichier : chaque chunk peut alors être sauvegardé, chargé en streaming ou rechargé séparément.

## JSONC et compression {#extensions}

Activez explicitement `JsonReadOptions::allowComments` et `allowTrailingCommas` pour accepter JSONC. Les deux valent `false` par défaut. `.alias("oldName")` sur un champ de schéma accepte un ancien nom JSON.

Fournissez un `ICompressionCodec` dans les options d'écriture et de lecture pour compresser les données. Les bibliothèques principales n'incluent que `RleCompressionCodec`, sans dépendance ; les codecs LZ4 et Zstd décrits ci-dessous sont facultatifs. La lecture nécessite le codec correspondant, avec le même identifiant. Un checksum détecte les corruptions accidentelles, pas les modifications malveillantes ; authentifiez séparément les données si votre application en a besoin.

## Codecs LZ4 et Zstd facultatifs {#codecs}

Configurez CyKive avec `-DCYKIVE_WITH_LZ4=ON` ou `-DCYKIVE_WITH_ZSTD=ON` ; les deux options valent `OFF` par défaut. CMake cherche d'abord le paquet propre à la bibliothèque (`find_package(lz4 CONFIG)` ou `find_package(zstd CONFIG)`), puis son en-tête et sa bibliothèque. Définissez `LZ4_ROOT`, `ZSTD_ROOT` ou `CMAKE_PREFIX_PATH` lorsqu'elles sont installées ailleurs. Liez `CyKive::Lz4` ou `CyKive::Zstd` : ces cibles ajoutent la bibliothèque et définissent `CYKIVE_HAS_LZ4=1` ou `CYKIVE_HAS_ZSTD=1`. Les autres cibles CyKive n'en dépendent jamais, et le paquet installé ne recherche de nouveau ces bibliothèques que si elles ont été activées.

```cpp
#include "cykive/compression/ZstdCodec.h"

cykive::ZstdCompressionCodec zstd(19);       // niveau, borné à la plage de la bibliothèque
cykive::WriteOptions write;
write.compression = &zstd;
auto bytes = cykive::BinaryWriter::writeDocument(save, write);

cykive::ReadOptions read;
read.compression = &zstd;                    // n'importe quel niveau relit n'importe quel niveau
auto restored = cykive::BinaryReader::readDocument<SaveGame>(bytes.value(), read);
```

| Codec | En-tête | Identifiant | Argument de niveau |
| --- | --- | --- | --- |
| `Lz4CompressionCodec` | `cykive/compression/Lz4Codec.h` | `"LZ41"` (`0x4C5A3431`) | `0` par défaut, `1` à `12` pour LZ4 HC, une valeur négative sélectionne le mode rapide avec cette accélération |
| `ZstdCompressionCodec` | `cykive/compression/ZstdCodec.h` | `"ZST1"` (`0x5A535431`) | Niveau Zstd, `3` par défaut |

LZ4 écrit un bloc brut sans trame LZ4, et l'entrée est limitée à environ 2 Gio. Zstd écrit une seule trame qui enregistre la taille de son contenu. Avant toute allocation, la décompression compare la taille déclarée à `ReadLimits::maxTotalAllocationBytes`. LZ4 rejette aussi une taille supérieure à 255 fois son entrée, impossible pour un bloc valide. Zstd exige que la taille du contenu de la trame corresponde à la taille déclarée et rejette les octets qui suivent la trame. Dans les deux cas, une taille décodée différente de la déclaration, ou une erreur de la bibliothèque, renvoie `CompressionError`.
