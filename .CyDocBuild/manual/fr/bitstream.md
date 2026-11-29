---
id: bitstream
title: Flux de bits et mises à jour différentielles
description: Compacter des valeurs bornées et transmettre les changements par rapport à une base.
section: Manuel
parent: overview
order: 50
sourceRevision: 4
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
- Les entiers de 32 et 64 bits envoient le varint zigzag de leur écart avec la valeur de base : un petit pas coûte 8 bits.
- `float` occupe 32 bits et `double` 64 bits, sans perte.
- Les structures imbriquées sont encodées champ par champ.
- Les chaînes et buffers d'octets envoient une édition : le préfixe et le suffixe communs sont repris de la base, seule la partie centrale modifiée est envoyée. Un remplacement complet est envoyé à la place s'il est plus court.
- Les séquences envoient les nombres d'éléments de la base et de la nouvelle valeur, puis un delta par élément. Les éléments ajoutés sont des deltas par rapport à une valeur par défaut. Les séquences de plus de `maxPerElementMaskSize` (256) éléments sont envoyées en entier.
- Les maps envoient les clés supprimées, puis chaque entrée ajoutée ou modifiée, avec un delta de sa valeur si elle existait déjà.
- `std::optional`, `std::variant` et les `std::unique_ptr`/`std::shared_ptr` non polymorphes envoient un bit de présence ou l'alternative, puis un delta de la valeur contenue. Les pointeurs polymorphes sont envoyés sous forme de blocs de valeur CyKive.

Un récepteur dont la base diffère par la longueur d'une chaîne, le nombre d'éléments ou les clés d'une map obtient `DeltaIncompatible` plutôt que des données fausses. Un objet inchangé coûte 5 octets, en-tête compris. `applyDeltaBytes` rejette les données qui suivent le delta. Les deltas ne sont pas compatibles avec ceux des versions précédentes. Les champs sans copie `std::string_view`/`std::span` ne peuvent pas être encodés en delta (`InvalidArgument`).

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

L'en-tête `cykive/net/SnapshotHistory.h`, entièrement inline, construit un protocole de snapshots relatifs à une base au-dessus de l'API des deltas. Un snapshot est un `cykive::net::Snapshot<T>`, c'est-à-dire un `std::vector<SnapshotEntity<T>>` dont chaque entrée associe un identifiant d'entité stable `id` (`uint32_t`) à son état `state`. Les identifiants doivent être strictement croissants ; `hasAscendingIds` le vérifie et `findEntity(snapshot, id)` recherche une entité. `SnapshotHistory<T>` est un tampon circulaire de capacité fixe (64 entrées par défaut) qui contient des couples `(tick, Snapshot<T>)`. Lorsqu'il est plein, `push` évince le snapshot le plus ancien. `push` renvoie `InvalidArgument` pour un tick qui n'est pas plus récent que le dernier, ou pour des identifiants non triés. Côté serveur, `acknowledge(clientId, tick)` enregistre le tick le plus récent reçu par un client. `baselineTick(clientId)` renvoie ce tick tant que l'historique le contient encore, et `std::nullopt` une fois qu'il a été évincé.

```cpp
cykive::net::Snapshot<Entity> world;                  // {id, state}, trié par id
world.push_back({playerId, player});
cykive::net::SnapshotHistory<Entity> server(64);
auto st = server.push(tick, world);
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

Les entités sont appariées par identifiant : l'apparition ou la disparition d'entités laisse donc le paquet sous forme de delta. Un paquet contient un bit qui indique si une base est utilisée, le tick de cette base (32 bits) le cas échéant, le tick du snapshot (32 bits) et un unique en-tête de delta. Viennent ensuite les entités supprimées, sous forme de positions dans la base codées par écarts, puis le nombre d'entités apparues. Suivent enfin toutes les entités courantes, dans l'ordre des identifiants. Une entité existante est un `writeDeltaBody` par rapport à l'entité de la base qui porte le même identifiant ; inchangée, elle coûte un bit, ou deux tant qu'il reste des entités apparues à intercaler. Une entité apparue porte son identifiant, sous forme d'écart avec l'identifiant précédent, et un delta par rapport à un `T` construit par défaut, qui doit être identique des deux côtés. Les nombres, écarts et identifiants utilisent un code gamma d'Elias : une plage d'identifiants contigus coûte un bit par identifiant. Sans base, toutes les entités sont apparues. `encodeSnapshot(tick, current, baseline, baselineTick, writer)` en est la forme de bas niveau ; passez `nullptr` comme base pour forcer un snapshot complet. Avec un `BitWriter` réutilisé, l'encodage n'alloue pas.

Le décodeur cherche la base dans l'historique du récepteur. Il décode par affectation par copie dans un emplacement de réserve du tampon circulaire, puis publie cet emplacement sous le nouveau tick. Une fois que chaque emplacement a contenu un snapshot, le décodage d'un paquet dont l'ensemble d'entités n'a pas changé n'alloue pas. Seuls les champs que DeltaCodec envoie sous forme de blocs, comme les chaînes ou les maps, peuvent encore allouer lorsqu'ils changent. Le décodeur renvoie `DeltaIncompatible` lorsque la base est inconnue ou a été évincée, ou lorsque l'empreinte du type ne correspond pas. Un tick périmé ou dupliqué renvoie `InvalidArgument` ; ignorez ce paquet. Les nombres qui dépassent `ReadLimits`, les bits restants du paquet ou le budget d'allocation sont rejetés avant toute allocation. En cas d'erreur, l'historique reste inchangé. `decodeSnapshotBytes` rejette aussi les données qui suivent le paquet. `decodeSnapshot(reader, history)` laisse ces données à l'appelant.

Les ticks peuvent boucler : ils sont comparés selon l'arithmétique des numéros de série, où `a` est plus récent que `b` lorsque `int32_t(a - b) > 0` (`isTickNewer`). Tous les ticks utilisés doivent donc rester à moins de 2^31 ticks les uns des autres, soit environ 1,1 an à 60 Hz. L'historique abandonne les snapshots qui se retrouvent une demi-plage derrière son tick le plus récent. Un récepteur qui prend davantage de retard voit tous les paquets comme périmés et doit appeler `clear()`. Utilisez la même capacité des deux côtés. Le transport, les accusés de réception, l'interpolation et la sécurité restent du ressort de l'application.
