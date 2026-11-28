---
id: bitstream
title: Flux de bits et mises à jour différentielles
description: Compacter des valeurs bornées et transmettre les changements par rapport à une base.
section: Manuel
parent: overview
order: 50
sourceRevision: 2
---

## Compacter une valeur {#packing}

`BitWriter` et `BitReader` rangent les bits du moins significatif au plus significatif. La lecture doit utiliser les mêmes bornes, nombres de bits et ordre d'opérations que l'écriture.

```cpp
cykive::BitWriter writer;
auto packed = writer.writeQuantizedFloat(0.75f, 0.0f, 1.0f, 10);
if (!packed) return 1;
cykive::BitReader reader(writer.buffer());
float value = 0;
auto unpacked = reader.readQuantizedFloat(0.0f, 1.0f, 10, value);
if (!unpacked) return 2;
```

La quantification échange de la précision contre une taille réduite. Utilisez `writeRangedInt` pour les entiers bornés et `writeUnitQuatSmallestThree` pour les quaternions unitaires. Smallest-Three stocke l'indice de la composante omise et trois composantes quantifiées ; les deux extrémités doivent choisir le même nombre de bits par composante. Validez les bornes et normalisez les quaternions dans l'application.

## Appliquer un delta {#deltas}

```cpp
auto patch = cykive::DeltaCodec::encodeDelta(baseline, current);
if (!patch) return 1;
auto restored = baseline;
auto status = cykive::DeltaCodec::applyDeltaBytes(restored, patch.value());
if (!status) return 2;
```

Gardez la même base et le même schéma des deux côtés. Un delta commence par une empreinte de 32 bits, calculée à partir de l'identifiant de type et de la version du schéma, puis par un bit qui indique si quelque chose a changé. Chaque champ prend ensuite un bit « modifié », suivi de sa nouvelle valeur s'il a changé. Les valeurs sont compactées au bit près :

- `bool` occupe 1 bit.
- Les entiers de 8 et 16 bits occupent 8 et 16 bits.
- Les entiers de 32 et 64 bits sont des varints compactés au bit près, en zigzag pour les entiers signés.
- `float` occupe 32 bits et `double` 64 bits, sans perte.
- Les structures imbriquées sont encodées champ par champ.
- Les petites séquences envoient un masque des éléments modifiés avec leur nombre d'éléments. Un récepteur dont la base a une autre taille obtient `DeltaIncompatible`.
- Les chaînes, maps, variants et pointeurs sont envoyés sous forme de blocs de valeur CyKive alignés sur l'octet ; les maps sous forme de suppressions et d'insertions.

Un objet inchangé coûte 5 octets, en-tête compris. `applyDeltaBytes` rejette les données qui suivent le delta. Les deltas ne sont pas compatibles avec le format à en-tête de 12 octets des versions précédentes.

Pour les snapshots réseau, envoyez un en-tête par paquet et un corps par entité. Une entité inchangée ne coûte alors qu'un bit :

```cpp
cykive::BitWriter packet;
cykive::DeltaCodec::writeDeltaHeader<Entity>(packet);
for (size_t i = 0; i < count; ++i) {
    if (!cykive::DeltaCodec::writeDeltaBody(baseline[i], current[i], packet)) return 1;
}
// Récepteur : readDeltaHeader<Entity>(reader), puis applyDeltaBody(state[i], reader) pour chaque entité.
```

`DeltaOptions::quantizeRangedFloats` est un mode facultatif et avec perte. Les champs à virgule flottante déclarés avec `.range(min, max, step)` sont alors envoyés sous forme d'entiers quantifiés : le pas fixe la résolution et, sans pas, `quantizationBits` (16) s'applique. Les valeurs hors bornes sont envoyées brutes et ne sont jamais tronquées. Spécialisez `DeltaValueCodec<T>` pour donner à un type son propre encodage, par exemple Smallest-Three pour un quaternion. La valeur entière est alors envoyée lorsqu'elle change.

Ce mécanisme peut servir aux surcharges de prefabs, aux entrées d'annulation et aux snapshots réseau. Les identifiants des bases, le transport, l'ordre des paquets et la résolution des conflits relèvent de l'application. Un delta n'est ni une migration de schéma ni un correctif applicable à n'importe quel objet.
