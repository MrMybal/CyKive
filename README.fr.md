# CyKive

Librairie **C++20 standalone** (licence MIT, zéro dépendance externe obligatoire) combinant sérialisation binaire/JSON/BitStream, versioning longue durée (« éternel ») et réflexion légère pour l'écosystème **Cyngine**.

## Fonctionnalités Clés
- **Binaire `.cykive` ultra-rapide et déterministe** : en-tête 40 octets little-endian, checksum XXH64, tableaux `BulkPodArray` contigus, allocateur `Arena` zéro-allocation, interface `ICompressionCodec` pluggable.
- **Versioning éternel sur 3 niveaux** : évolution automatique par `FieldId` + `UnknownFieldsBag`, chaînes de migrations explicites (`v1 -> v2 -> v3 -> vN`) avec détection de cycles/trous, et mode *self-describing* (`SchemaTable` + `DynamicDocument`).
- **JSON / JSONC C++20 pur** : clés triées Git-friendly, support des `.alias(...)`, migrations JSON, conversion sans perte `.cykive` <-> `.json` + outil `cykive_cli`.
- **BitStream & Delta-Diff** : quaternions *Smallest-Three*, flottants quantifiés, `DeltaCodec` récursif pour Prefabs `CyECS`, Undo/Redo et snapshots réseau.

Voir [docs/ConsumerHandoff.md](docs/ConsumerHandoff.md) pour le contrat d'intégration CMake `CyKive::CyKive`.
