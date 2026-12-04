---
id: tracing
title: Debug with CyInsightLib
description: Capture CyKive timings, byte counts and errors in an application-owned session.
section: Manual
parent: overview
order: 65
revision: 2
---

## Enable tracing {#build}

`CYKIVE_TRACE` defaults to `OFF`: ordinary builds neither fetch CyInsightLib nor link its runtime, and instrumentation arguments are not evaluated. To instrument CyKive and its public templates:

```sh
cmake -S . -B build/trace -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCYKIVE_TRACE=ON -DCYKIVE_BUILD_CLI=ON
cmake --build build/trace
```

The build reuses an existing `CyInsightLib::CyInsightLib` target or installed package. Otherwise it fetches revision `bc844721f2c1be0d037cc506be4f7d0d921329a4` from the private [CyInsightLib repository](https://github.com/MrMybal/CyInsightLib). Use your Git credential manager. `FETCHCONTENT_SOURCE_DIR_CYINSIGHTLIB` can point at an offline checkout of this revision.

Only CyKive targets receive these settings. CySkalyr, CySokl and compression libraries are not instrumented by this integration. The fetched runtime is shared, with one runtime per process.

## Capture a CLI command {#cli}

```sh
cykive_cli --trace inspect.cytrace inspect save.cykive
cykive_cli --trace convert.cytrace to-json save.cykive save.json
```

Place `--trace` before the command in a tracing build. Without this option, the CLI starts no session and opens no trace file. If tracing cannot start, it reports the error and still runs the command, preserving the command's exit code.

## Let the application own the session {#session}

Link your application to `CyKive::CyKive` or its component targets. The exported `CyKive::Trace` rules propagate the mode and common runtime to callers of instrumented templates. Use the same mode for every translation unit that instantiates these headers.

In a tracing build, wrap the [quickstart's Settings example](doc:quickstart#example) with:

```cpp
#include <CyInsightLib/CyInsight.hpp>

cyi::Session session;
cyi::Config config;
config.file = "save.cytrace";
std::string error;
const bool tracing = session.Start(config, error);
auto bytes = cykive::BinaryWriter::writeDocument(Settings{75});
session.Stop();
```

Check `tracing` and `bytes` independently. An empty `config.file` enables live-only collection. Call `Read()` from the control/UI thread, outside measured work; with `background_thread=false`, call `Pump()` explicitly. Close measured scopes and join workers before stopping. Keep modules with trace descriptors loaded until then, and never manage a session in `DllMain`. The library creates no session and chooses no file.

A traced installed CyKive package finds the common CyInsightLib package. The fetched SDK is installed alongside CyKive; an existing provider must be deployed separately. Windows CLI/test targets copy the shared runtime DLL beside them. Other applications must deploy it too. Linux/Android packaging must resolve the same runtime through the application's loader paths. See the [integration guide](https://github.com/MrMybal/CyInsightLib/blob/bc844721f2c1be0d037cc506be4f7d0d921329a4/docs/Integration.md).

## Recorded operations {#events}

`CyKive.*` scopes cover typed binary/JSON reads and writes, dynamic documents and comparison, migrations, runtime field access, deltas and snapshots. Byte metrics describe inputs and successful outputs. `CyKive.Errors` and `CyKive.Error` record calls to `Status::error`, including expected rejection of invalid input.

Enabled instrumentation adds overhead; `OFF` removes these calls. Check CyInsightLib's dropped-event diagnostics before considering a capture complete.
