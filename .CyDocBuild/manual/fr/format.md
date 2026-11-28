---
id: format
title: Référence du format binaire
description: Comprendre l’en-tête, les indicateurs et les types binaires de la version 1.
section: Référence
parent: serialization
order: 70
sourceRevision: 1
---

## En-tête fixe {#header}

Tous les entiers de taille fixe utilisent l'ordre little-endian. L'en-tête occupe exactement 40 octets.

| Décalage | Taille | Champ |
| --- | --- | --- |
| 0 | 8 | Signature : `C Y K I V E 00 01` |
| 8 | 4 | Indicateurs de l'en-tête |
| 12 | 4 | Version du schéma racine |
| 16 | 8 | Identifiant du type racine |
| 24 | 8 | Taille de la charge utile en octets |
| 32 | 8 | Checksum XXH64 de la charge utile si activé |

Les indicateurs sont `EmbeddedSchema=1`, `CompressedBlocks=2`, `Deterministic=4` et `HasChecksum=8`. Les blocs compressés contiennent un identifiant de codec, la taille décompressée et les octets compressés. Un schéma embarqué précède la structure racine dans le corps décompressé.

## Types binaires {#wire-types}

| ID | Type | Encodage |
| --- | --- | --- |
| 0 | VarIntUnsigned | LEB128 non signé, au plus 10 octets |
| 1 | VarIntSigned | ZigZag puis LEB128 |
| 2 / 3 | Fixed32 / Fixed64 | 4 / 8 octets little-endian |
| 4 | Bytes | Longueur en octets VarUInt, puis données |
| 5 | Struct | Taille en octets, version du schéma, nombre de champs et champs |
| 6 | Sequence | Taille en octets, nombre, type binaire des éléments et éléments |
| 7 | BulkPodArray | Catégorie numérique, nombre et données little-endian contiguës |
| 8 | Map | Taille en octets, nombre, types binaires des clés/valeurs et entrées |
| 9 | Optional | Octet de présence, puis type binaire interne et valeur si présente |
| 10 | Variant | Taille en octets, identifiant du type concret, type binaire interne et valeur |
| 11 | Null | Aucune donnée |

Chaque champ d'une structure commence par un identifiant sur 16 bits et un type binaire sur 8 bits. Les encadrements en octets permettent de borner la lecture et d'ignorer les valeurs inconnues. Préférez les lecteurs publics aux manipulations manuelles du format, et consultez les [règles d'identité des schémas](doc:versioning#identities) si vous implémentez un autre producteur.
