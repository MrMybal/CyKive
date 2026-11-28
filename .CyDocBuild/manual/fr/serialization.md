---
id: serialization
title: Documents binaires et JSON
description: Choisir une représentation, configurer le décodage et préserver les informations du format.
section: Manuel
parent: overview
order: 20
sourceRevision: 2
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

## JSONC et compression {#extensions}

Activez explicitement `JsonReadOptions::allowComments` et `allowTrailingCommas` pour accepter JSONC. Les deux valent `false` par défaut. `.alias("oldName")` sur un champ de schéma accepte un ancien nom JSON.

Fournissez un `ICompressionCodec` dans les options d'écriture et de lecture pour compresser les données. CyKive ne livre aucun codec LZ4 ou Zstd. La lecture nécessite le codec correspondant, avec le même identifiant. Un checksum détecte les corruptions accidentelles, pas les modifications malveillantes ; authentifiez séparément les données si votre application en a besoin.
