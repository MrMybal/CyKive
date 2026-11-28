---
id: bitstream
title: Bitstreams and delta updates
description: Pack bounded values and transmit changes relative to a baseline.
section: Manual
parent: overview
order: 50
revision: 1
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

Keep the baseline and schema consistent on both sides. Deltas carry type/schema checks and recursively encode changed fields, small sequence element masks and map removals/upserts. The full delta includes framing even when no fields change; do not assume every unchanged object occupies one bit on the wire.

This mechanism can support prefab overrides, undo entries and network snapshots. Baseline identifiers, delivery, packet ordering and conflict resolution belong to your application. A delta is not a schema migration or a general patch that can be applied to any object.
