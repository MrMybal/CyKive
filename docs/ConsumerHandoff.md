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
| `CyKive::CySkalyr` | Canonical schemas of CySkalyr maths types (`<cykive/reflect/CySkalyrAdapters.h>`), only when CyKive is built with `CYKIVE_WITH_CYSKALYR=ON` (see section 3.7) | `CySkalyr::CySkalyr` 0.6 (and CySokl through it) |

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
find_package(CyKive CONFIG REQUIRED)   # finds CySkalyr 0.6 (and CySokl) only when the adapter was installed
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
A CyKive built without the option neither needs nor looks for CySkalyr. The package asks for CySkalyr 0.6 or any later 0.x (validated against 0.6.0, 0.7.0 and 0.8.0); a shared CySkalyr 0.7+ on Linux needs no `LD_LIBRARY_PATH` (its library carries a run path to CySokl). The CySkalyr target
propagates `-ffp-contract=off` to GCC / Clang consumers (harmless for serialization).

**Format rules** (permanent once a library has written a file):

- The schema name is CySkalyr's stable name, word for word: `kTypeName = cysokl::typeName<T>()`
  (`"CySkalyr.DVec3"`). f32 and f64 twins therefore have distinct names. The type id written in a
  `.cykive` header is CyKive's own hash of that name (`typeIdOf<T>()`), not the value of
  `cysokl::TypeId`: same name, two independent id spaces that never mix.
- Field ids start at 1 in member order and are never reused; `kVersion = 1` for every type.
- Defaults are the members of a default-constructed object (`T{}`). They only apply when a field is
  absent while reading: writers always write every field, defaults included.
- Values are stored as they are, at full precision (f64 as 8 raw bytes, integers as zigzag varints):
  no quantization, no unit or frame conversion. CySkalyr's conventions (1 unit = 1 cm, +X forward,
  +Y right, +Z up, left-handed) are **not** encoded in the file.
- `-0.0`, infinities, subnormals and the largest values are kept bit for bit, in binary and in JSON
  (`{"__float":"Infinity"}`). NaN stays NaN; deterministic writes (the default) store the canonical
  NaN, non-deterministic writes keep sign and payload.

**Lot 0** (the frozen bytes are in `tests/CySkalyrAdaptersRegression.cpp`):

| Schema name | C++ type | Version | Fields (id name: type, wire) | Default (`T{}`) |
| --- | --- | --- | --- | --- |
| `CySkalyr.DVec3` | `cyskalyr::DVec3` (`TVec3<f64>`) | 1 | 1 `x`, 2 `y`, 3 `z`: f64, `Fixed64` | `(0, 0, 0)` |
| `CySkalyr.DQuat` | `cyskalyr::DQuat` (`TQuat<f64>`) | 1 | 1 `x`, 2 `y`, 3 `z`, 4 `w`: f64, `Fixed64` | `(0, 0, 0, 1)` (identity) |
| `CySkalyr.SectorCoord` | `cyskalyr::SectorCoord` | 1 | 1 `x`, 2 `y`, 3 `z`: i64, `VarIntSigned` | `(0, 0, 0)` |

Encoded size: a `DVec3` document body is 36 bytes (39 as a field of another struct), a `DQuat` 47
(50), a `SectorCoord` 15 to 42 depending on the values. Large arrays of points are better stored as
separate arrays of scalars (bulk arrays) than as sequences of structs.

**MSVC Debug / ASan.** The CySkalyr and CySokl packages are Release builds, which a Debug or ASan
executable cannot link with MSVC. `scripts/ci.py` (step `cyskalyr-asan`) builds both from the last
commit of the sibling checkouts (`git archive`, not their working trees) into `build/deps/`.

---

## 4. Verification Status

- Compiles cleanly with `/W4` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang), C++20, zero external dependencies.
- 7 automated test suites (`Contracts`, `ReflectionRegression`, `BinaryRegression`, `VersioningRegression` with frozen hex fixtures `v1/v2/v3 -> v4`, `JsonAndConvertRegression`, `BitStreamDeltaRegression`, `SecurityFuzzRegression`).
- Verified under AddressSanitizer (`CYKIVE_SANITIZE_ADDRESS=ON`) and external `find_package(CyKive CONFIG REQUIRED)` consumer smoke build.
- CySkalyr adapter (lot 0): `cykive_cyskalyr_adapters` passes with MSVC (Release; Debug + ASan), Clang (Windows and Linux), GCC 13 (Release, ASan + UBSan), `CYKIVE_FORCE_PORTABLE_ENDIAN` (MSVC, GCC, Clang) and on a Meta Quest 3 (Android 14, arm64) with the same frozen bytes; `scripts/ci.py` steps `cyskalyr*`.
