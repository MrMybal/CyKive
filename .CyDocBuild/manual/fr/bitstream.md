---
id: bitstream
title: Flux de bits et mises à jour différentielles
description: Compacter des valeurs bornées et transmettre les changements par rapport à une base.
section: Manuel
parent: overview
order: 50
sourceRevision: 1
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

Gardez la même base et le même schéma des deux côtés. Les deltas vérifient le type et le schéma, puis encodent récursivement les champs modifiés, les masques d'éléments des petites séquences et les suppressions/insertions des maps. Le delta complet contient un encadrement même sans changement ; un objet inchangé n'occupe donc pas systématiquement un seul bit dans le flux.

Ce mécanisme peut servir aux surcharges de prefabs, aux entrées d'annulation et aux snapshots réseau. Les identifiants des bases, le transport, l'ordre des paquets et la résolution des conflits relèvent de l'application. Un delta n'est ni une migration de schéma ni un correctif applicable à n'importe quel objet.
