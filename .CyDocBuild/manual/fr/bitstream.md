---
id: bitstream
title: Flux de bits et mises à jour différentielles
description: Compacter des valeurs bornées et transmettre les changements par rapport à une base.
section: Manuel
parent: overview
order: 50
sourceRevision: 3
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

## Snapshots réseau {#snapshots}

L'en-tête `cykive/net/SnapshotHistory.h`, entièrement inline, construit un protocole de snapshots relatifs à une base au-dessus de l'API des deltas. `SnapshotHistory<T>` est un tampon circulaire de capacité fixe (64 entrées par défaut) qui contient des snapshots `(tick, std::vector<T>)`. Lorsqu'il est plein, `push` évince le snapshot le plus ancien. Les ticks doivent être strictement croissants : sinon, `push` renvoie `InvalidArgument`. Côté serveur, `acknowledge(clientId, tick)` enregistre le tick le plus récent reçu par un client. `baselineTick(clientId)` renvoie ce tick tant que l'historique le contient encore, et `std::nullopt` une fois qu'il a été évincé.

```cpp
cykive::net::SnapshotHistory<Entity> server(64);
auto st = server.push(tick, world);                   // world : std::vector<Entity>
if (!st) return 1;
packet.reset();                                       // BitWriter réutilisé
st = cykive::net::encodeSnapshotForClient(server, clientId, tick, world, packet);
if (!st) return 2;
// À la réception d'un accusé : server.acknowledge(clientId, ackedTick);

cykive::net::SnapshotHistory<Entity> client(64);     // récepteur
cykive::net::SnapshotPacketInfo info;
st = cykive::net::decodeSnapshotBytes(packet.buffer(), client, {}, &info);
if (st) sendAck(info.tick);                           // client.latest() vaut maintenant l'état du serveur
```

Un paquet contient un bit qui indique si une base est utilisée, le tick de cette base (32 bits) le cas échéant, le tick du snapshot (32 bits), le nombre d'entités (varint) et un unique en-tête de delta. Suit un `writeDeltaBody` par entité, si bien qu'une entité inchangée coûte un bit. Sans base, chaque entité est encodée comme un delta par rapport à un `T` construit par défaut, qui doit être identique des deux côtés. `encodeSnapshot(tick, current, baseline, baselineTick, writer)` en est la forme de bas niveau ; passez `nullptr` comme base pour forcer un snapshot complet. Avec un `BitWriter` réutilisé, l'encodage n'alloue pas. Seuls les champs que DeltaCodec envoie sous forme de blocs, comme les chaînes ou les maps, allouent encore lorsqu'ils changent.

Le décodeur cherche la base dans l'historique du récepteur, applique le paquet à une copie de cette base et range le résultat sous le nouveau tick. Il renvoie `DeltaIncompatible` lorsque la base est inconnue ou a été évincée, lorsque le nombre d'entités diffère de celui de la base, ou lorsque l'empreinte du type ne correspond pas. Un tick périmé ou dupliqué renvoie `InvalidArgument` ; ignorez ce paquet. En cas d'erreur, l'historique reste inchangé. `decodeSnapshotBytes` rejette aussi les données qui suivent le paquet. `decodeSnapshot(reader, history)` laisse ces données à l'appelant.

Les entités sont identifiées par leur indice dans le vecteur. Lorsque le nombre d'entités change, l'encodeur envoie automatiquement un snapshot complet. Si des entités sont insérées, supprimées ou réordonnées, envoyez un snapshot complet ou maintenez dans l'application une correspondance stable entre identifiant et indice. Utilisez la même capacité des deux côtés. Les ticks ne bouclent pas : réinitialisez les deux historiques avant le débordement du tick `uint32_t` (environ 2,2 ans à 60 Hz). Le transport, les accusés de réception, l'interpolation et la sécurité restent du ressort de l'application.
