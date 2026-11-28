---
id: troubleshooting
title: Resolve an error
description: Diagnose configuration, format, migration and decoding failures.
section: Manual
parent: overview
order: 90
revision: 1
---

## Operation errors {#errors}

Start with the returned `Status::toString()` or `Result<T>::status().toString()`. Preserve the error code and field path in your application's diagnostics.

| Symptom | Check and remedy |
| --- | --- |
| CMake cannot find CyKive | Install the library and set `CMAKE_PREFIX_PATH` to the install prefix, not the source or include directory. |
| `InvalidMagic` / `UnsupportedVersion` | Confirm the input is a CyKive document using the expected wire-format version. |
| `ChecksumMismatch` / `UnexpectedEof` | Check the file size, transfer and complete payload; recover an intact original rather than ignoring integrity errors. |
| `TypeMismatch` | Match the target schema's persistent type name to the stored root type. |
| `MigrationNotFound` | Supply the registry, register the full version path, and attach historical JSON decoders for JSON input. |
| `MigrationCycleDetected` / `MigrationGapDetected` | Correct the registered conversion chain and rerun `validate()`. |
| `DepthLimitExceeded` / `AllocationLimitExceeded` | Check the data and application limits; raise only the limit required by legitimate input. |
| JSONC is rejected | Enable comments and trailing commas separately in `JsonReadOptions`. |
| CLI `to-bin` rejects JSON | Use the dynamic JSON produced by CLI `to-json`; ordinary application JSON needs a typed schema workflow. |
| Delta fails or reconstructs unexpected values | Match the type, schema and exact baseline; also check delivery/order in your application. |

## Manual navigation {#manual}

Open `Documentation.html` with its complete `DocData/` directory. Choose English or French from the language selector. Search by a task or API name; Ctrl+K opens the search dialog. The tree groups child pages under their parent topics.

If local reading fails after copying the manual, restore the entire generated directory without changing relative paths. A repository's HTML source viewer is not the manual reader.
