# Reflection & Editor / UI / MCP Integration

A single `TypeSchema<T>::describe(auto& s)` declaration powers binary serialization, JSON, migrations, delta-diff, and runtime editor tooling (`CyGameSDK`, `CyUI`, `CyMCPSDK`).

- `FieldMeta` stores `id`, `name`, `aliases`, `category`, `tooltip`, `range(min, max, step)`, `flags` (`Hidden`, `ReadOnly`, `Transient`, `Deprecated`, `Color`, `AngleDegrees`, `AssetRef`, `DeltaTrack`, `Normalized`), `valueKind`, `wireType`, and `fieldTypeId`.
- `TypeRegistry` exposes runtime iteration over fields and dynamic read/write via `DynamicValue` (`getField`, `setField`, `getFieldById`, `setFieldById`) on opaque `void*` component instances.
- Polymorphic hierarchies are registered via `registerDerived<Base, Derived>`, `registerPolymorphicBinary<Base, Derived>`, and `registerPolymorphicJson<Base, Derived>` without ever relying on `typeid(T).name()`.
