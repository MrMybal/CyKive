---
id: bitstream
title: Bitstreams and delta updates
description: Pack bounded values and transmit changes relative to a baseline.
section: Manual
parent: overview
order: 50
revision: 3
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
- 32- and 64-bit integers are bit-packed varints, zigzag-encoded when signed.
- `float` takes 32 bits and `double` 64 bits, losslessly.
- Nested structs are encoded field by field.
- Small sequences send a mask of changed elements together with their element count. A receiver whose baseline has another size gets `DeltaIncompatible`.
- Strings, maps, variants and pointers are sent as byte-aligned CyKive value blobs; maps as removals and upserts.

An unchanged object costs 5 bytes with its header. `applyDeltaBytes` rejects data that follows the delta. Deltas are not compatible with the 12-byte header format of earlier builds.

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

The header-only `cykive/net/SnapshotHistory.h` builds a baseline-relative snapshot protocol on top of the delta API. `SnapshotHistory<T>` is a fixed-capacity ring buffer (64 entries by default) of `(tick, std::vector<T>)` snapshots. When it is full, `push` evicts the oldest snapshot. Ticks must be strictly increasing: `push` returns `InvalidArgument` otherwise. On the server, `acknowledge(clientId, tick)` records the newest tick a client received. `baselineTick(clientId)` returns that tick while the history still holds it, or `std::nullopt` once it has been evicted.

```cpp
cykive::net::SnapshotHistory<Entity> server(64);
auto st = server.push(tick, world);                   // world: std::vector<Entity>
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

A packet holds one bit that says whether a baseline is used, the baseline tick (32 bits) when one is, the snapshot tick (32 bits), the entity count (varint) and a single delta header. One `writeDeltaBody` per entity follows, so an unchanged entity costs one bit. Without a baseline, each entity is encoded as a delta against a default-constructed `T`, which must be identical on both ends. `encodeSnapshot(tick, current, baseline, baselineTick, writer)` is the lower-level form; pass `nullptr` as the baseline to force a full snapshot. With a reused `BitWriter`, encoding does not allocate. Only fields that DeltaCodec sends as blobs, such as strings or maps, still allocate when they change.

The decoder looks up the baseline in the receiver's history, applies the packet to a copy of it and stores the result under the new tick. It returns `DeltaIncompatible` when the baseline is unknown or was evicted, when the entity count differs from the baseline, or when the type fingerprint does not match. A stale or duplicate tick returns `InvalidArgument`; drop that packet. On error the history is left unchanged. `decodeSnapshotBytes` also rejects data that follows the packet. `decodeSnapshot(reader, history)` leaves that data to the caller.

Entities are identified by their index in the vector. When the entity count changes, the encoder sends a full snapshot automatically. If entities are inserted, removed or reordered, send a full snapshot or keep a stable id-to-index mapping in your application. Use the same capacity on both ends. Ticks do not wrap around: reset both histories before the `uint32_t` tick overflows (about 2.2 years at 60 Hz). Transport, acknowledgements, interpolation and security remain the application's responsibility.
