# Delta-Diff & BitStream

- `BitWriter` / `BitReader`: exact LSB-first bit packing, `writeRangedInt`/`readRangedInt`, `writeQuantizedFloat`/`readQuantizedFloat`, and `writeUnitQuatSmallestThree`/`readUnitQuatSmallestThree` (32 bits at 10 bits/component = 4x compression with < 0.003 rad max angular error).
- `DeltaCodec`: schema-driven recursive diffing between `baseline` and `current`:
  - Unchanged structs cost 1 bit.
  - Modified structs emit a compact per-field dirty bitmask followed only by modified fields (recursively for sub-structs, per-element masked arrays/vectors up to 256 elements, and removed/upserted map diffs).
  - Directly powers `CyECS` Prefab overrides, `CyGameSDK` Undo/Redo stacks, and multiplayer delta snapshots.
