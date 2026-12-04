# CyKive — Consumer Handoff (`CyECS`, `CyGameSDK`, `Cyveyl`, `Cyphys`)

> Ready-to-consume integration contract for downstream Cyngine modules linking against **`CyKive::CyKive`**.

---

## 1. CMake Integration

Install `CyKive` once (or point `CMAKE_PREFIX_PATH` to the install prefix, e.g. `CyKive/build/install`):

```bash
cmake -S CyKive -B CyKive/build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build CyKive/build/release
cmake --install CyKive/build/release --prefix CyKive/build/install
```

Then consume in `CyECS` (or any downstream CMakeLists.txt):

```cmake
find_package(CyKive CONFIG REQUIRED)

target_link_libraries(cyecs_core
    PUBLIC
        CyKive::CyKive     # Umbrella target: Core + Json + BitStream
        # Or link selectively:
        # CyKive::Core
        # CyKive::Json
        # CyKive::BitStream
)
```

### Exported Targets

| Target | Contents | External Dependencies |
| --- | --- | --- |
| `CyKive::Core` | Reflection (`TypeSchema`, `TypeRegistry`), Binary `.cykive`, XXH64, `Arena`, `ReadLimits`, `MigrationRegistry`, `SchemaTable`, `DynamicDocument`, `UnknownFieldsBag`, `ICompressionCodec` | None (pure C++20 STL) |
| `CyKive::Json` | Deterministic JSON/JSONC reader & writer, `.alias(...)`, JSON migrations, lossless `.cykive` <-> `.json` conversion | `CyKive::Core` |
| `CyKive::BitStream` | Exact bit-packing, `RangedInt`, `QuantizedFloat`, Smallest-Three quaternions, recursive `DeltaCodec` | `CyKive::Core` |
| `CyKive::CyKive` | Complete umbrella target (`Core` + `Json` + `BitStream`) | None |
| `CyKive::CySkalyr` | Canonical schemas of CySkalyr maths types (`<cykive/reflect/CySkalyrAdapters.h>`), only when CyKive is built with `CYKIVE_WITH_CYSKALYR=ON` (see section 3.7) | `CySkalyr::CySkalyr` 0.9 (and CySokl through it) |

---

## 2. Declaring Component Schemas in `CyECS`

Zero intrusive macros are required. Specialize `cykive::TypeSchema<T>` once per component:

```cpp
#include <cykive/CyKive.h>

namespace cykive {

template <>
struct TypeSchema<cyecs::Transform> {
    static constexpr std::string_view kTypeName = "cyecs.Transform";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("position", &cyecs::Transform::position)
            .defaultValue(Double3{0.0, 0.0, 0.0})
            .alias("pos")
            .category("Transform");
        s.template field<2>("rotation", &cyecs::Transform::rotation)
            .defaultValue(Quat{0.0f, 0.0f, 0.0f, 1.0f});
        s.template field<3>("scale", &cyecs::Transform::scale)
            .defaultValue(Float3{1.0f, 1.0f, 1.0f})
            .range(0.001, 10000.0);
    }
};

} // namespace cykive
```

### Stability Guarantees for `CyECS`
- `typeIdOf<T>()` is a `constexpr` 64-bit XXH64 hash of `kTypeName` — never `typeid(T).name()`, stable across MSVC/Clang/GCC and Windows/Linux/macOS/Android.
- `FieldId` (`uint16_t`, non-zero) is permanent: fields can be freely renamed without breaking existing binary scenes or prefabs.
- Maps (`std::map` & `std::unordered_map`) are automatically sorted by key before encoding; NaNs are canonicalized in deterministic mode (`WriteOptions::deterministic = true`).

---

## 3. Core `CyECS` Workflows

### 3.1 Scene & Sector Streaming (Binary `.cykive`)
```cpp
cykive::WriteOptions wOpts;
wOpts.embedSchema = true; // Optional: enables cykive_cli inspect / diff without C++ headers
auto bytes = cykive::BinaryWriter::writeDocument(sectorChunk, wOpts);

cykive::ReadOptions rOpts;
rOpts.migrations = &migrationRegistry;
rOpts.limits.maxTotalAllocationBytes = 256ULL * 1024ULL * 1024ULL;
auto loaded = cykive::BinaryReader::readDocument<SectorChunk>(bytes.value(), rOpts);
```

### 3.2 Prefabs + Overrides (`DeltaCodec`)
```cpp
// Save only fields overridden relative to the Prefab archetype:
auto overrideBlob = cykive::DeltaCodec::encodeDelta(prefabComponent, instanceComponent);

// Later, instantiate from an updated Prefab and re-apply saved overrides:
Component rebuilt = updatedPrefabComponent;
cykive::Status st = cykive::DeltaCodec::applyDeltaBytes(rebuilt, overrideBlob.value());
```

### 3.3 Netcode Snapshots & Rollback
- Use `cykive::DeltaCodec::writeDelta(ackedState, currentState, bitWriter)` for compact bitmasked delta packets.
- Use `BitWriter::writeUnitQuatSmallestThree(x, y, z, w, 10)` (4 bytes per unit quaternion, < 0.003 rad error) and `writeQuantizedFloat` / `writeRangedInt`.

### 3.4 Runtime Editor Inspection (`CyGameSDK` / `CyUI` / `CyMCPSDK`)
```cpp
auto& reg = cykive::TypeRegistry::global();
const auto& info = reg.registerType<cyecs::Transform>();
for (const auto& field : info.fields) {
    // Expose field.meta.name, category, range, flags, tooltip to UI/MCP
    auto currentVal = field.getDynamic(componentPtr);
}
(void)cykive::TypeRegistry::setField(info, componentPtr, "scale", cykive::DynamicValue(2.0));
```

### 3.5 Eternal Schema Migrations
```cpp
cykive::MigrationRegistry migrations;
(void)migrations.addMigration<TransformV1, TransformV2>([](const TransformV1& old, TransformV2& out) {
    // Structural conversion v1 -> v2
});
migrations.attachJsonDecoder<TransformV1>(); // Enables identical migration path on JSON files
assert(migrations.validate().isOk());        // Detects cycles and gaps at startup
```

### 3.6 Pluggable Compression (Optional LZ4 / Zstd)
Implement `cykive::ICompressionCodec` (`codecId()`, `compress()`, `decompress()` respecting `ReadLimits`) and pass it in `WriteOptions::compression` / `ReadOptions::compression`. `CyKive` itself keeps zero external dependencies.

### 3.7 CySkalyr Maths Types (optional adapter `CyKive::CySkalyr`)

Every Cyngine library persists the same `cyskalyr::` maths types. Their schemas are defined **once**,
in `<cykive/reflect/CySkalyrAdapters.h>`, and every library uses that header.

> **Rule: never specialize `cykive::TypeSchema` for a `cyskalyr::` type anywhere else.** Two
> specializations of the same type break the one-definition rule, and two different field layouts
> make the files of one library unreadable by another. A missing type is added to this header by
> CyKive, on request. A type receives a schema only if CySkalyr pins its name with
> `CY_STABLE_TYPE_NAME`.

**Enable it.** Build (or install) CyKive with the option and the CySkalyr / CySokl packages:

```bash
cmake -S CyKive -B CyKive/build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCYKIVE_WITH_CYSKALYR=ON \
      -DCMAKE_PREFIX_PATH="<abs>/CySkalyr/build/install;<abs>/CySokl/build/install"
```

```cmake
find_package(CyKive 0.5 CONFIG REQUIRED)   # finds CySkalyr 0.9 (and CySokl) only when the adapter was installed
target_link_libraries(my_lib PUBLIC CyKive::CyKive CyKive::CySkalyr)
```

```cpp
#include <cykive/CyKive.h>
#include <cykive/reflect/CySkalyrAdapters.h>   // not included by CyKive.h; defines CYKIVE_HAS_CYSKALYR via the target
```

The installed packages of this checkout carry the adapter, each validated against the matching
sibling packages: `build/install` (Windows, static CySkalyr), `build/install-shared` (Windows,
CySkalyr / CySokl DLLs), `build/install-linux`, `build/install-linux-shared` and
`build/install-android-arm64-v8a`. CyKive itself is static in all of them
(`python scripts/install_prefixes.py` rebuilds them; an official prefix is never deleted: each is
installed beside it, verified with `tests/consumer/CySkalyrAdapter`, then copied over file by file).
A CyKive built without the option neither needs nor looks for CySkalyr. Since CyKive 0.4 the package asks for CySkalyr 0.9 or any later 0.x (the lot 1 types `RigidTransform`, `DRigidTransform` and `WorldRigidTransform` appeared in CySkalyr 0.9.0; validated against 0.9.0, 0.10.0, 0.11.0, 0.11.1 and 0.12.0, with the same frozen bytes; the lot 2 schema, `Vec3A`, exists only with CySkalyr 0.12 or later: `CYKIVE_CYSKALYR_HAS_VEC3A` is then 1); a shared CySkalyr 0.7+ on Linux needs no `LD_LIBRARY_PATH` (its library carries a run path to CySokl). The CySkalyr target
propagates `-ffp-contract=off` to GCC / Clang consumers (harmless for serialization).

**Format rules** (permanent once a library has written a file):

- The schema name is CySkalyr's stable name, word for word: `kTypeName = cysokl::typeName<T>()`
  (`"CySkalyr.DVec3"`). f32 and f64 twins therefore have distinct names. The type id written in a
  `.cykive` header is CyKive's own hash of that name (`typeIdOf<T>()`), not the value of
  `cysokl::TypeId`: same name, two independent id spaces that never mix.
- Field ids start at 1 in member order and are never reused; `kVersion = 1` for every type.
- A member that is itself a CySkalyr type is a nested struct with its own canonical schema: a
  `CySkalyr.Transform` holds a `CySkalyr.Quat` and two `CySkalyr.Vec3`. There is no packed form.
- Matrices are written in their memory layout, never transposed: `Mat3` / `Mat4` column by column
  (`c0`, `c1`, ...; in a column, `x y z (w)` are rows 0 to 2 (3)), `Mat3x4` row by row (`r0`, `r1`,
  `r2`; `w` is the translation, the GPU instance layout of CySkalyr).
- Defaults are the members of a default-constructed object (`T{}`). They only apply when a field is
  absent while reading (that member then takes the value of `T{}`, even when reading into an object
  that already holds other values): writers always write every field, defaults included.
- Values are stored as they are, at full precision (f32 as 4 raw bytes, f64 as 8, integers as
  zigzag varints, `Color8` channels as varints): no quantization, no unit or frame conversion.
  CySkalyr's conventions (1 unit = 1 cm, +X forward, +Y right, +Z up, left-handed, degrees in
  `Rotator` and `Hsv`) are **not** encoded in the file.
- **Invariants are not checked when reading.** A unit quaternion, a unit ray direction or plane
  normal, `lower <= upper` in a box, a non-negative radius: none of these is verified. Reading
  assigns the members; it does not go through the constructors and their debug checks. A valid
  value comes back bit for bit, but a damaged or hand-edited file can produce an invalid one:
  **validating is the caller's job.**
- `-0.0`, infinities (including the empty box `Aabb{}`, made of `+inf` / `-inf`), subnormals and the
  extreme values come back bit for bit, in binary and in JSON (`{"__float":"Infinity"}`).
- **NaN.** Non-deterministic binary writes keep a NaN bit for bit (sign and payload). Deterministic
  binary writes (the default) and JSON give it back as the canonical quiet NaN (`0x7FC00000` in f32,
  `0x7FF8000000000000` in f64): sign and payload are lost.
- **An f32 is written in JSON with its exact value as a double**: `0.6f` reads `0.6000000238418579`,
  `0.8f` reads `0.800000011920929`. It reads back to the same f32, bit for bit, but it is not the
  short decimal one would type.

**Guard.** Each schema checks at compile time that CySkalyr still pins the stable name and that the
type has exactly the described public data members, in this order and with these types. If
CySkalyr changes a type, every file that includes the header stops compiling until CyKive updates
the schema on purpose, instead of silently writing another format.

**Schemas** (lots 0, 1 and 2; the frozen bytes and digests are in
`tests/CySkalyrAdaptersRegression.cpp`). All are version 1. Scalars are `Fixed32` (f32), `Fixed64`
(f64), `VarIntSigned` (i32, i64) or `VarIntUnsigned` (u8); a CySkalyr type as a member is a nested
`Struct`. Size is the document payload of `T{}` in bytes (integers are varints, so their size depends on the values): add the 40-byte file header for a whole
document, or 3 bytes for a field of another struct.

| Schema name(s) | Fields (id name) | Member types | Default (`T{}`) | Size |
| --- | --- | --- | --- | --- |
| `CySkalyr.Vec2` / `DVec2` / `IVec2` | 1 `x`, 2 `y` | f32 / f64 / i32 | `(0, 0)` | 17 / 25 / 11 (up to 19) |
| `CySkalyr.Vec3` / `DVec3` / `IVec3` | 1 `x`, 2 `y`, 3 `z` | f32 / f64 / i32 | `(0, 0, 0)` | 24 / 36 / 15 (up to 27) |
| `CySkalyr.Vec4` / `DVec4` / `IVec4` | 1 `x`, 2 `y`, 3 `z`, 4 `w` | f32 / f64 / i32 | `(0, 0, 0, 0)` | 31 / 47 / 19 (up to 35) |
| `CySkalyr.Quat` / `DQuat` | 1 `x`, 2 `y`, 3 `z`, 4 `w` | f32 / f64 | identity, `w = 1` | 31 / 47 |
| `CySkalyr.Rotator` | 1 `pitch`, 2 `yaw`, 3 `roll` (degrees) | f32 | `(0, 0, 0)` | 24 |
| `CySkalyr.Transform` / `DTransform` | 1 `rotation`, 2 `translation`, 3 `scale` | `Quat`, `Vec3`, `Vec3` / `DQuat`, `DVec3`, `DVec3` | identity, scale `(1, 1, 1)` | 91 / 132 |
| `CySkalyr.RigidTransform` / `DRigidTransform` | 1 `rotation`, 2 `translation` | `Quat`, `Vec3` / `DQuat`, `DVec3` | identity at the origin | 64 / 92 |
| `CySkalyr.WorldRigidTransform` | 1 `rotation`, 2 `translation` | `Quat`, `DVec3` | identity at the origin | 76 |
| `CySkalyr.Mat3` / `DMat3` | 1 `c0`, 2 `c1`, 3 `c2` (columns) | `Vec3` / `DVec3` | identity | 84 / 120 |
| `CySkalyr.Mat4` / `DMat4` | 1 `c0`, 2 `c1`, 3 `c2`, 4 `c3` (columns) | `Vec4` / `DVec4` | identity | 140 / 204 |
| `CySkalyr.Mat3x4` / `DMat3x4` | 1 `r0`, 2 `r1`, 3 `r2` (rows) | `Vec4` / `DVec4` | identity | 105 / 154 |
| `CySkalyr.Aabb` / `DAabb` | 1 `lower`, 2 `upper` | `Vec3` / `DVec3` | empty: `+inf` / `-inf` | 57 / 81 |
| `CySkalyr.Sphere` / `DSphere` | 1 `center`, 2 `radius` | `Vec3`, f32 / `DVec3`, f64 | origin, 0 | 37 / 53 |
| `CySkalyr.Plane` / `DPlane` | 1 `normal`, 2 `d` | `Vec3`, f32 / `DVec3`, f64 | `(0, 0, 1)`, 0 | 37 / 53 |
| `CySkalyr.Ray` / `DRay` | 1 `origin`, 2 `direction` | `Vec3` / `DVec3` | origin, `(1, 0, 0)` | 57 / 81 |
| `CySkalyr.Segment` / `DSegment` | 1 `a`, 2 `b` | `Vec3` / `DVec3` | origin, origin | 57 / 81 |
| `CySkalyr.Capsule` / `DCapsule` | 1 `a`, 2 `b`, 3 `radius` | `Vec3`, `Vec3`, f32 / `DVec3`, `DVec3`, f64 | origin, origin, 0 | 64 / 92 |
| `CySkalyr.Obb` / `DObb` | 1 `rotation`, 2 `center`, 3 `halfExtents` | `Quat`, `Vec3`, `Vec3` / `DQuat`, `DVec3`, `DVec3` | identity, origin, `(0, 0, 0)` | 91 / 132 |
| `CySkalyr.Triangle` / `DTriangle` | 1 `a`, 2 `b`, 3 `c` | `Vec3` / `DVec3` | three times the origin | 84 / 120 |
| `CySkalyr.Color` / `Color8` | 1 `r`, 2 `g`, 3 `b`, 4 `a` | f32 (linear) / u8 (sRGB) | opaque black, `a = 1` / `255` | 31 / 20 (19 to 23) |
| `CySkalyr.Hsv` | 1 `hue` (degrees), 2 `saturation`, 3 `value` | f32 | `(0, 0, 0)` | 24 |
| `CySkalyr.SectorCoord` | 1 `x`, 2 `y`, 3 `z` | i64 | `(0, 0, 0)` | 15 (up to 42) |
| `CySkalyr.Vec3A` (lot 2, CySkalyr 0.12+) | 1 `x`, 2 `y`, 3 `z` | f32 | `(0, 0, 0)` | 24 |

`Vec3A` is written with the payload of a `Vec3` under its own name (another type id): a document
of one is not readable as the other. Its fourth float, `padding`, is not a component (CySkalyr never
compares or hashes it): it is not written, a delta ignores it, and reading leaves it as it is (0 in
a value read as a new object, the padding of `Vec3A{}`). Store data as `Vec3` and keep `Vec3A` for solver storage, as CySkalyr
advises; both are saved at the same size.

The size is about twice the raw memory size (a `Mat4` is 64 bytes in memory and 140 in the file):
each nested struct and each field carry their own header. Large arrays of points or matrices are
better stored as separate arrays of scalars (bulk arrays) than as sequences of structs. Not covered
on purpose: query results (`RayHit`, `SweepHit`, `RaySlabs`, ...), the `batch/` SoA types,
`Frustum`, `DualQuat`, the `Half` types, and `Vec3Wide` / `Mat3Wide` (four lanes for computation, no stable name).

**CyOrbe's transforms are other schemas.** `cyorbe.LocalTransform` and `cyorbe.WorldTransform`
(version 2, defined by CyOrbe) number their fields 1 `translation`, 2 `rotation`, 3 `scale`;
`CySkalyr.DTransform` numbers them in member order, 1 `rotation`, 2 `translation`, 3 `scale`. They
are two different schemas with two different type names: a `DTransform` nested directly in a
struct is **not** readable as a `LocalTransform`, nor the other way round. Read each field as the
type that was written.

**MSVC Debug / ASan.** The CySkalyr and CySokl packages are Release builds, which a Debug or ASan
executable cannot link with MSVC. `scripts/ci.py` (step `cyskalyr-asan`) builds both from the last
commit of the sibling checkouts (`git archive`, not their working trees) into `build/deps/`.

---

## 4. Verification Status

- Compiles cleanly with `/W4` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang), C++20, zero external dependencies.
- 7 automated test suites (`Contracts`, `ReflectionRegression`, `BinaryRegression`, `VersioningRegression` with frozen hex fixtures `v1/v2/v3 -> v4`, `JsonAndConvertRegression`, `BitStreamDeltaRegression`, `SecurityFuzzRegression`).
- Verified under AddressSanitizer (`CYKIVE_SANITIZE_ADDRESS=ON`) and external `find_package(CyKive CONFIG REQUIRED)` consumer smoke build.
- CySkalyr adapter (lots 0, 1 and 2, 44 schemas with CySkalyr 0.12; 43 with an earlier one): `cykive_cyskalyr_adapters` passes with MSVC (Release; Debug + ASan), Clang (Windows and Linux), GCC 13 (Release, ASan + UBSan), `CYKIVE_FORCE_PORTABLE_ENDIAN` (MSVC, GCC, Clang) and on a Meta Quest 3 (Android 14, arm64) with the same frozen bytes; `scripts/ci.py` steps `cyskalyr*`.
