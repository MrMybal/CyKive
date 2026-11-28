# CyKive 0.1.0

[Français](VERSION.fr.md)

**Stage:** development · **Distribution:** source · **C++:** C++20 · **License:** [MIT](LICENSE).

## Initial implementation

- Binary serialization, schema evolution, unknown-field retention and explicit migration chains.
- JSON/JSONC, typed and dynamic conversion, runtime reflection, bitstreams and recursive deltas.
- Optional CLI and examples, with exported CMake targets.
- English/French manual generated with **CyDoc 0.2.0**, separate from the **CyKive 0.1.0** product version.

The binary wire format is **1**, with magic bytes `CYKIVE\0\x01`. This is separate from the library version and each application's `TypeSchema<T>::kVersion`. Keep persistent type names and field IDs stable.

## Limitations

- This source tree does not supply prebuilt platform packages. CI configurations and the Android helper do not establish universal target compatibility.
- Compression uses `ICompressionCodec`; LZ4 and Zstd implementations are not bundled.
- Typed JSON emits non-finite floats as `null`. Use dynamic wire conversion when preserving binary type information matters; arbitrary JSON is not necessarily a CyKive document.
- Deltas require a compatible type, schema and baseline; they do not replace schema migrations.
- Read limits apply to decoding. The CLI loads its input file into memory before decoding.
- XXH64 detects accidental changes; it does not authenticate documents.

Confirmed bugs are tracked in [GitHub issues](https://github.com/MrMybal/CyKive/issues); this file does not provide a bug-by-bug inventory.
