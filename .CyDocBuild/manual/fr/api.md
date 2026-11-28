---
id: api
title: Points d’entrée de l’API publique
description: Retrouver les en-têtes publics, les opérations principales et les contrats de résultat.
section: Référence
parent: overview
order: 80
sourceRevision: 1
---

## En-têtes et opérations {#entry-points}

Utilisez `#include <cykive/CyKive.h>` pour l'interface complète ou incluez séparément les en-têtes suivants. Tous les noms appartiennent à l'espace `cykive`. `T` désigne une valeur prise en charge avec un schéma déclaré lorsque nécessaire.

| En-tête sous `cykive/` | Opération | Contrat |
| --- | --- | --- |
| `binary/BinaryWriter.h` | `BinaryWriter::writeDocument<T>(const T&, const WriteOptions& = {})` | `Result<std::vector<uint8_t>>` ; possède les octets encodés |
| `binary/BinaryReader.h` | `BinaryReader::readDocument<T>(std::span<const uint8_t>, const ReadOptions& = {})` | `Result<T>` ; décode avec les limites configurées |
| `json/JsonWriter.h` | `JsonWriter::writeToString<T>(const T&, const JsonWriteOptions& = {})` | `Result<std::string>` ; JSON UTF-8 |
| `json/JsonReader.h` | `JsonReader::readFromString<T>(std::string_view, const JsonReadOptions& = {})` | `Result<T>` ; décodage JSON typé |
| `json/Convert.h` | `convertBinaryToJson<T>` / `convertJsonToBinary<T>` | Conversion typée utilisant `TypeSchema<T>` |
| `json/Convert.h` | `convertDynamicBinaryToJson` / `convertDynamicJsonToBinary` | Conversion conservant la représentation dynamique du format |
| `versioning/DynamicDocument.h` | `DynamicDocument::readFromBytes` / `writeToBytes` / `diff` | Inspection, encodage et comparaison de documents dynamiques |
| `versioning/MigrationRegistry.h` | `addMigration<FromT, ToT>` / `validate` | Enregistrement des conversions applicatives et contrôle de la chaîne |
| `reflect/TypeRegistry.h` | `registerType<T>` / `getField` / `setField` | Métadonnées et accès dynamique contrôlé aux champs |
| `bitstream/DeltaCodec.h` | `DeltaCodec::encodeDelta<T>` / `applyDeltaBytes<T>` | Encodage des changements et application à la base correspondante |

## Résultats et durées de vie {#results}

Testez `Result<T>` ou `Status` comme un booléen avant d'utiliser un résultat. En cas d'échec, `status()` expose un `ErrorCode`, un message et un éventuel chemin de champ. `Status::toString()` met ces informations en forme.

Les spans d'entrée et pointeurs d'objets désignent une mémoire appartenant à l'appelant pendant l'opération. Les options contiennent des pointeurs vers des registres, codecs et arènes ; gardez ces objets vivants pendant l'opération et tant qu'une vue renvoyée dépend du stockage de l'arène. Les vecteurs d'octets et chaînes renvoyés possèdent leurs données.

Cette référence recense les principaux points d'entrée applicatifs. Les en-têtes installés contiennent toutes les surcharges publiques. Consultez les [limites et options](doc:serialization#options), les [migrations](doc:versioning#migrations) et les [flux de bits](doc:bitstream#packing) pour leur utilisation pratique.
