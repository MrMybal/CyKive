---
id: bitstream
title: Bitstreams and delta updates
description: Pack bounded values and transmit changes relative to a baseline.
section: Manual
parent: overview
order: 50
revision: 2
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
