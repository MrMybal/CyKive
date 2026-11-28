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

---

## 4. Verification Status

- Compiles cleanly with `/W4` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang), C++20, zero external dependencies.
- 7 automated test suites (`Contracts`, `ReflectionRegression`, `BinaryRegression`, `VersioningRegression` with frozen hex fixtures `v1/v2/v3 -> v4`, `JsonAndConvertRegression`, `BitStreamDeltaRegression`, `SecurityFuzzRegression`).
- Verified under AddressSanitizer (`CYKIVE_SANITIZE_ADDRESS=ON`) and external `find_package(CyKive CONFIG REQUIRED)` consumer smoke build.
