---
id: overview
title: CyKive
description: Choose a workflow for persistence, inspection or delta updates.
section: Manual
order: 0
revision: 6
---

## One schema, several workflows {#workflows}

CyKive 0.5.0 is a standalone C++20 library for developers building save systems, editable configuration, asset tools or state synchronization. Declare a stable `TypeSchema<T>` once, then use its field IDs and metadata throughout your application.

```diagram
{"type":"flow","title":"Schema-driven data","description":"A type schema feeds persistence and runtime tools.","nodes":[{"id":"schema","label":"TypeSchema<T>","x":0,"y":80},{"id":"storage","label":"Binary / JSON","x":260,"y":0},{"id":"tools","label":"Reflection / Delta","x":260,"y":160}],"edges":[{"from":"schema","to":"storage"},{"from":"schema","to":"tools"}]}
```

## Start here {#start}

- [Integrate and serialize a value](doc:quickstart#example).
- [Choose binary, JSON or dynamic conversion](doc:serialization#formats).
- [Evolve persistent data](doc:versioning#identities).
- [Inspect fields at runtime](doc:reflection#registry).
- [Encode snapshots and changes](doc:bitstream#deltas).
- [Use the command-line tool](doc:cli#commands).
- [Capture timings and errors with CyInsightLib](doc:tracing#build).
- [Look up public entry points](doc:api#entry-points) or [resolve an error](doc:troubleshooting#errors).

## Versions and responsibilities {#versions}

The library version, wire-format version **1** and application schema versions are independent. Keep the type name and field IDs stable for persisted data. Explicit migrations supply application-specific conversions; compatibility is not automatic for arbitrary structural changes.

CyKive has no mandatory external library dependency. Compression is an optional application-provided codec. The separate manual reader uses CyDoc **0.2.0**. CyKive and CyDoc retain their respective MIT notices.
