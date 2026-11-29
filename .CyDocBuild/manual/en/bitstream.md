---
id: bitstream
title: Bitstreams and delta updates
description: Pack bounded values and transmit changes relative to a baseline.
section: Manual
parent: overview
order: 50
revision: 4
---

## Pack a value {#packing}

`BitWriter` and `BitReader` pack bits least-significant-bit first. The reader must use the same ranges, bit counts and operation order as the writer.

```cpp
cykive::BitWriter writer;
auto packed = writer.writeQuantizedFloat(0.75f, 0.0f, 1.0f, 10);
if (!packed) return 1;
cykive::BitReader reader(writer.buffer());
float value = 0;
auto unpacked = reader.readQuantizedFloat(0.0f, 1.0f, 10, value);
if (!unpacked) return 2;
```

Quantization trades precision for size. Use `writeRangedInt` for bounded integers and `writeUnitQuatSmallestThree` for unit quaternions. Smallest-Three stores the omitted component's index plus three quantized components; both ends must agree on bits per component. Validate ranges and normalize quaternions in the application.

## Apply a delta {#deltas}

```cpp
auto patch = cykive::DeltaCodec::encodeDelta(baseline, current);
if (!patch) return 1;
auto restored = baseline;
auto status = cykive::DeltaCodec::applyDeltaBytes(restored, patch.value());
if (!status) return 2;
```

Keep the baseline and schema consistent on both sides. A delta starts with a 32-bit fingerprint of the type ID and schema version, then one bit that says whether anything changed. Each field then takes one "changed" bit, followed by its new value when it changed. Values are bit-packed:

- `bool` takes 1 bit.
- 8- and 16-bit integers take 8 and 16 bits.
- 32- and 64-bit integers send the zigzag varint of the difference from the baseline value, so small steps take 8 bits.
- `float` takes 32 bits and `double` 64 bits, losslessly.
- Nested structs are encoded field by field.
- Strings and byte buffers send an edit: the shared prefix and suffix are kept from the baseline and only the changed middle is sent. A full replacement is sent instead when it is shorter.
- Sequences send the baseline and new element counts, then a delta per element. Appended elements are deltas against a default value. Sequences longer than `maxPerElementMaskSize` (256) are sent whole.
- Maps send the removed keys, then each added or changed entry, with a delta of its value when it already existed.
- `std::optional`, `std::variant` and non-polymorphic `std::unique_ptr`/`std::shared_ptr` send a presence bit or the alternative, then a delta of the contained value. Polymorphic pointers are sent as CyKive value blobs.

A receiver whose baseline differs in string length, element count or map keys gets `DeltaIncompatible` instead of wrong data. An unchanged object costs 5 bytes with its header. `applyDeltaBytes` rejects data that follows the delta. Deltas are not compatible with those of earlier builds. Zero-copy `std::string_view`/`std::span` fields cannot be delta-encoded (`InvalidArgument`).

For network snapshots, send one header per packet and one body per entity. An unchanged entity then costs a single bit:

```cpp
cykive::BitWriter packet;
cykive::DeltaCodec::writeDeltaHeader<Entity>(packet);
for (size_t i = 0; i < count; ++i) {
    if (!cykive::DeltaCodec::writeDeltaBody(baseline[i], current[i], packet)) return 1;
}
// Receiver: readDeltaHeader<Entity>(reader), then applyDeltaBody(state[i], reader) per entity.
```

`DeltaOptions::quantizeRangedFloats` is an opt-in, lossy mode. Floating-point fields declared with `.range(min, max, step)` are then sent as quantized integers: the step sets the resolution, and without a step `quantizationBits` (16) is used. Values outside the range are sent raw and are never clamped. Specialize `DeltaValueCodec<T>` to give a type its own encoding, for example Smallest-Three for a quaternion. The whole value is then sent when it changes.

This mechanism can support prefab overrides, undo entries and network snapshots. Baseline identifiers, delivery, packet ordering and conflict resolution belong to your application. A delta is not a schema migration or a general patch that can be applied to any object.

## Network snapshots {#snapshots}

The header-only `cykive/net/SnapshotHistory.h` builds a baseline-relative snapshot protocol on top of the delta API. A snapshot is a `cykive::net::Snapshot<T>`, that is a `std::vector<SnapshotEntity<T>>` where each entry pairs a stable `uint32_t` entity `id` with its `state`. Ids must be strictly increasing; `hasAscendingIds` checks this and `findEntity(snapshot, id)` looks an entity up. `SnapshotHistory<T>` is a fixed-capacity ring buffer (64 entries by default) of `(tick, Snapshot<T>)`. When it is full, `push` evicts the oldest snapshot. `push` returns `InvalidArgument` for a tick that is not newer than the latest one or for unsorted ids. On the server, `acknowledge(clientId, tick)` records the newest tick a client received. `baselineTick(clientId)` returns that tick while the history still holds it, or `std::nullopt` once it has been evicted.

```cpp
cykive::net::Snapshot<Entity> world;                  // {id, state}, sorted by id
world.push_back({playerId, player});
cykive::net::SnapshotHistory<Entity> server(64);
auto st = server.push(tick, world);
if (!st) return 1;
packet.reset();                                       // reused BitWriter
st = cykive::net::encodeSnapshotForClient(server, clientId, tick, world, packet);
if (!st) return 2;
// When an ack arrives: server.acknowledge(clientId, ackedTick);

cykive::net::SnapshotHistory<Entity> client(64);     // receiver
cykive::net::SnapshotPacketInfo info;
st = cykive::net::decodeSnapshotBytes(packet.buffer(), client, {}, &info);
if (st) sendAck(info.tick);                           // client.latest() is now the server state
```

Entities are matched by id, so spawning or despawning entities keeps the packet a delta. A packet holds one bit that says whether a baseline is used, the baseline tick (32 bits) when one is, the snapshot tick (32 bits) and a single delta header. Next come the removed entities, as delta-coded positions in the baseline, and the number of spawned entities. Then every current entity follows in id order. An existing entity is a `writeDeltaBody` against the baseline entity with the same id; unchanged, it costs one bit, or two while spawned entities remain to be interleaved. A spawned entity carries its id, as a gap from the previous id, and a delta against a default-constructed `T`, which must be identical on both ends. Counts, gaps and ids use an Elias gamma code, so a contiguous range of ids costs one bit per id. Without a baseline, every entity is spawned. `encodeSnapshot(tick, current, baseline, baselineTick, writer)` is the lower-level form; pass `nullptr` as the baseline to force a full snapshot. With a reused `BitWriter`, encoding does not allocate.

The decoder looks up the baseline in the receiver's history. It decodes into a spare slot of the ring by copy-assignment, then publishes that slot under the new tick. Once every slot has held a snapshot, decoding a packet whose entity set did not change does not allocate. Only fields that DeltaCodec sends as blobs, such as strings or maps, may still allocate when they change. The decoder returns `DeltaIncompatible` when the baseline is unknown or was evicted, or when the type fingerprint does not match. A stale or duplicate tick returns `InvalidArgument`; drop that packet. Counts that exceed `ReadLimits`, the remaining packet bits or the allocation budget are rejected before any allocation. On error, the history is left unchanged. `decodeSnapshotBytes` also rejects data that follows the packet. `decodeSnapshot(reader, history)` leaves that data to the caller.

Ticks may wrap around: they are compared with serial-number arithmetic, where `a` is newer than `b` when `int32_t(a - b) > 0` (`isTickNewer`). Every tick in use must therefore stay less than 2^31 ticks from the others, about 1.1 years at 60 Hz. The history drops snapshots that fall half a range behind its newest tick. A receiver that falls further behind sees every packet as stale and must call `clear()`. Use the same capacity on both ends. Transport, acknowledgements, interpolation and security remain the application's responsibility.
