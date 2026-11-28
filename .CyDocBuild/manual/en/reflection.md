---
id: reflection
title: Inspect fields at runtime
description: Use schema metadata to implement editors and tools.
section: Manual
parent: overview
order: 40
revision: 1
---

## Register a type {#registry}

The same `TypeSchema<T>` used for serialization feeds `TypeRegistry`. After declaring the schema and constructing an object:

```cpp
auto& registry = cykive::TypeRegistry::global();
const auto& info = registry.registerType<Settings>();
auto value = cykive::TypeRegistry::getField(info, &settings, "volume");
auto status = cykive::TypeRegistry::setField(
    info, &settings, "volume", cykive::DynamicValue(uint64_t(75)));
```

Check the returned result/status. The opaque object pointer must designate a live object of the registered type. Reflection does not make an arbitrary pointer type-safe.

## Describe editor controls {#metadata}

Chain `.category(...)`, `.tooltip(...)`, `.range(min, max, step)` and `.flags(...)` onto schema fields. Runtime field metadata includes the permanent ID, name, aliases, value kind, wire type and these presentation hints. `info.fields` provides field iteration and each field's `getDynamic` accessor.

Flags include `Hidden`, `ReadOnly`, `Transient`, `Deprecated`, `Color`, `AngleDegrees`, `AssetRef`, `DeltaTrack` and `Normalized`. Your editor decides how to present the hints; CyKive does not supply a graphical inspector.

## Polymorphic values {#polymorphism}

Register derived types through `registerDerived<Base, Derived>`, `registerPolymorphicBinary<Base, Derived>` and `registerPolymorphicJson<Base, Derived>` as appropriate. Pass the registry through serialization options. Persistent identity comes from schema names, not compiler-specific RTTI names.
