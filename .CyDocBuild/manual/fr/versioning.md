---
id: versioning
title: Faire évoluer un schéma
description: Préserver les identités des champs, conserver les données inconnues et enregistrer des migrations.
section: Manuel
parent: serialization
order: 30
sourceRevision: 1
---

## Identités stables {#identities}

`TypeSchema<T>::kTypeName` produit l'identifiant de type stable sur 64 bits. Gardez-le inchangé lorsque vous renommez un type C++. Les identifiants de champs sont des `uint16_t` non nuls ; ne réutilisez jamais un ancien identifiant pour un champ sans rapport. Les noms peuvent changer sans modifier l'identité binaire ; utilisez des alias pour les anciens noms JSON.

Pour un champ ajouté, déclarez `.defaultValue(...)`. Pour un champ retiré, réservez définitivement son ancien identifiant. Les représentations numériques compatibles peuvent être promues à la lecture ; utilisez une migration explicite lorsque la signification, la structure ou les unités changent.

## Conserver les champs inconnus {#unknown-fields}

Ajoutez `cykive::UnknownFieldsBag unknown;` à l'objet et appelez `s.unknownFields(&MyType::unknown)` dans son schéma. Un ancien code peut ainsi préserver les champs binaires inconnus lorsqu'il lit et réécrit des documents plus récents. Sans ce conteneur, les champs inconnus acceptés sont ignorés au lieu d'être conservés.

## Enregistrer une chaîne {#migrations}

Les types historiques partagent un `kTypeName` et déclarent des `kVersion` différents. Après déclaration des deux schémas :

```cpp
cykive::MigrationRegistry migrations;
auto added = migrations.addMigration<SaveV1, SaveV2>(
    [](const SaveV1& old, SaveV2& out) { out.score = old.points; });
if (!added) return 1;
migrations.attachJsonDecoder<SaveV1>();
if (!migrations.validate()) return 2;
cykive::ReadOptions options;
options.migrations = &migrations;
```

Fournissez le registre à `BinaryReader::readDocument<SaveV2>`. Pour JSON, placez le même registre dans `JsonReadOptions::migrations` ; attachez les décodeurs des types historiques utilisés par la chaîne. Gardez le registre vivant pendant toute la lecture.

Enregistrez chaque conversion nécessaire pour atteindre la version courante. La validation signale les cycles et les trous de migration ; elle ne peut pas prouver que le code applicatif préserve la signification des données. Conservez des données historiques représentatives lorsque votre application évolue.

## Documents auto-descriptifs {#self-describing}

`WriteOptions::embedSchema = true` stocke une `SchemaTable` pour l'inspection via `DynamicDocument` ou la [CLI](doc:cli#commands). Ces métadonnées décrivent la structure stockée ; elles ne remplacent pas les migrations applicatives.
