<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/en/overview">Manual · local HTML</a><br>
      <a href="https://github.com/MrMybal/CyKive">Repository</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle">
      <strong>CyKive</strong><br><sub>C++20 · Binary · JSON · BitStream</sub>
    </td>
    <td width="300" align="right" valign="top">
      <p><sub>Library license</sub><br><a href="LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.md"><strong>CyKive 0.4.0</strong></a><br><strong>Development</strong></p>
      <sub>Source distribution</sub>
    </td>
  </tr>
</table>

<h1 align="center">CyKive</h1>

A standalone **C++20 serialization, schema versioning and reflection library** for application, engine and tools developers. One schema declaration supports binary saves, readable JSON, migrations, runtime inspection and delta updates. The library has no mandatory external dependencies.

> **Development · 0.4.0**
>
> The initial implementation is available as source. Review the [version notes and limitations](VERSION.md) before integration and report problems in the [issue tracker](https://github.com/MrMybal/CyKive/issues).

## Working with CyKive

Give each persistent type a stable name and each field a permanent numeric ID. CyKive uses these IDs to read older data, apply defaults and optionally retain unknown fields. Explicit migration chains handle structural changes that need application code.

Use `.cykive` documents for storage, JSON/JSONC for editable data, and bitstreams or schema-driven deltas for snapshots, prefabs and undo systems. The optional `cykive_cli` inspects, validates, converts and compares documents without application headers. Embedded schemas retain readable field names.

The [bilingual manual](Documentation/Documentation.html#/en/overview) covers integration, a complete C++ example, serialization, migrations, reflection, deltas, the CLI and troubleshooting. After cloning or downloading the repository, open `Documentation/Documentation.html` directly in a browser, keeping `DocData/` beside it. GitHub's repository viewer displays HTML source rather than running the reader.

## Features

- **Deterministic binary:** 40-byte little-endian header, XXH64 checksum, sorted maps, numeric bulk arrays and scalar/AVX2/NEON copy paths.
- **Persistent schemas:** permanent `FieldId` values, defaults, optional `UnknownFieldsBag`, chained `MigrationRegistry` conversions and optional embedded `SchemaTable` metadata.
- **JSON/JSONC:** typed read/write, aliases, sorted keys, configurable comments/trailing commas and a dynamic conversion representation retaining wire metadata.
- **Bitstreams and deltas:** ranged integers, quantized floats, Smallest-Three quaternions and recursive field changes. Deltas require the matching baseline and schema.
- **Runtime reflection:** field metadata and dynamic read/write through `TypeRegistry`, driven by the same `TypeSchema<T>` declaration.

---

## Installation

Use a C++20 compiler, **CMake 3.24+** and Ninja. On Windows, run the commands in an x64 Visual Studio developer terminal. The repository includes CMake presets and an Android build helper for local source builds; these are not prebuilt platform downloads.

```sh
git clone https://github.com/MrMybal/CyKive.git
cd CyKive
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCYKIVE_BUILD_TESTS=ON -DCYKIVE_BUILD_CLI=ON -DCYKIVE_BUILD_EXAMPLES=ON
cmake --build build/release
ctest --test-dir build/release --output-on-failure
cmake --install build/release --prefix build/install
```

## Use the library

Point `CMAKE_PREFIX_PATH` at the install prefix, then link an exported target:

```cmake
find_package(CyKive CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE CyKive::CyKive)
```

Include `<cykive/CyKive.h>`, specialize `cykive::TypeSchema<T>`, then call `BinaryWriter::writeDocument(value)` and `BinaryReader::readDocument<T>(bytes)`. Check each `Result` before accessing its value. The [quickstart](Documentation/Documentation.html#/en/quickstart#example) provides a complete program.

Link `CyKive::Core`, `CyKive::Json` or `CyKive::BitStream` separately when appropriate. See the [consumer contract](docs/ConsumerHandoff.md).

<details>
<summary>Build options and examples</summary>

`CYKIVE_TRACE=ON` enables optional CyInsightLib timings, byte metrics and error logs in CyKive only. The tracing CLI accepts `--trace capture.cytrace` before a command. Applications own the shared session; see the [tracing guide](Documentation/Documentation.html#/en/tracing). The default `OFF` build needs no CyInsightLib headers, runtime or network access.

Product options default to `OFF`: `CYKIVE_BUILD_TESTS`, `CYKIVE_BUILD_CLI`, `CYKIVE_BUILD_EXAMPLES`, `CYKIVE_BUILD_MEASUREMENTS`, `CYKIVE_BUILD_BENCHMARKS`, `CYKIVE_BUILD_LIBFUZZER` (Clang), `CYKIVE_WITH_LZ4`, `CYKIVE_WITH_ZSTD` and `CYKIVE_SANITIZE_ADDRESS`. `python scripts/ci.py` runs every configuration whose toolchain is installed (MSVC, ASan, Clang, GCC in WSL, Android NDK, fuzzing, install check) and prints a summary.

`python scripts/validate_cyngine.py` builds and tests CyKive as the Cyngine engine compiles it (its Clang 23, its options through `CYKIVE_CYNGINE_STRICT`, its four tiers through `CYKIVE_CYNGINE_TIER`); the [build manifest](docs/BuildManifest.md) lists what a build system that compiles the sources itself must know.

Run `build/release/cykive_example_BasicSerialization` (add `.exe` on Windows) for a binary/JSON round trip. Other [examples](examples/) cover migrations, reflection and prefab/network deltas.

Python 3 is needed for the optional build/validation scripts. The C++ build and reading the manual need no Node.js. The separate [documentation toolchain](.CyDocBuild/README.md) uses Node.js 22+ and pins **CyDoc 0.2.0**.

</details>

---

## License

CyKive uses the [MIT license](LICENSE). Copyright © 2026 MrMybal CyberAlien.

| Library · source | License · text | Use / scope |
| --- | --- | --- |
| CyKive C++ library | [MIT](LICENSE) | Core, JSON, BitStream and CLI; no mandatory third-party runtime library. |
| [CyInsightLib](https://github.com/MrMybal/CyInsightLib) | [MIT](https://github.com/MrMybal/CyInsightLib/blob/fc67532b4e4d4a848820e537b594ccb003ef3895/LICENSE) | Optional shared tracing runtime, only with `CYKIVE_TRACE=ON`. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT notice](Documentation/DocData/assets/CyDoc-LICENSE.txt) | Manual reader and documentation tool; separate from the C++ library. |
| [marked](https://github.com/markedjs/marked) | [MIT](https://github.com/markedjs/marked/blob/v17.0.6/LICENSE.md) | Build-time Markdown compilation. |
| [PrismJS](https://github.com/PrismJS/prism) | [MIT](https://github.com/PrismJS/prism/blob/v1.30.0/LICENSE) | Build-time code highlighting. |
| [esbuild](https://github.com/evanw/esbuild) | [MIT](https://github.com/evanw/esbuild/blob/v0.25.12/LICENSE.md) | Documentation reader bundling. |

Retain the supplied license notices when redistributing the library or manual. Exact documentation tool versions appear in [.CyDocBuild/package-lock.json](.CyDocBuild/package-lock.json).

## References

- [English manual](Documentation/Documentation.html#/en/overview) · [Manuel français](Documentation/Documentation.html#/fr/overview)
- [Version notes](VERSION.md) · [Wire format](docs/BinaryFormat.md) · [Examples](examples/)
- [Source repository](https://github.com/MrMybal/CyKive) · [Issue tracker](https://github.com/MrMybal/CyKive/issues)
