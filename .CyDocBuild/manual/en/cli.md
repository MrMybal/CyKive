---
id: cli
title: Inspect and convert files
description: Use cykive_cli for inspection, conversion, validation and semantic comparison.
section: Manual
parent: serialization
order: 60
revision: 1
---

## Commands {#commands}

Build with `CYKIVE_BUILD_CLI=ON`. The executable is `build/release/cykive_cli` for the documented Ninja build; add `.exe` on Windows. Replace the file names below with your own documents.

```sh
cykive_cli inspect save.cykive
cykive_cli validate save.cykive
cykive_cli to-json save.cykive save.json
cykive_cli to-bin save.json restored.cykive
cykive_cli diff save.cykive restored.cykive
```

`inspect` prints the document summary. `validate` parses the dynamic document and checks the encoded data. `to-json` writes to stdout when its output path is omitted. `to-bin` expects CyKive's dynamic JSON representation, such as output from `to-json`, rather than an arbitrary configuration JSON file.

## Readable names {#names}

Set `WriteOptions::embedSchema = true` in the producing application to retain field names and schema metadata for inspection. Without those metadata, dynamic fields can appear as numeric names such as `#1`.

## Exit status and file handling {#exit-codes}

| Command | Code | Meaning |
| --- | --- | --- |
| Successful operation | `0` | Operation completed; `diff` found no differences |
| `validate` | `1` | Document validation failed |
| `diff` | `1` | Semantic differences were found and printed |
| Usage or other operation error | `2` | Read the message on stderr |

Output files are truncated if they already exist. Choose a separate destination when you need to keep the original. The CLI loads the full input file before decoding; decoding limits do not cap that initial allocation. For a bounded application workflow, check file size before loading it.
