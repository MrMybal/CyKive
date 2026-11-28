# Build the CyKive manual

The documentation toolchain uses the bundled **CyDoc 0.2.0** archive, built from the official [CyDoc project](https://github.com/MrMybal/CyDoc). Node.js 22+ and npm are needed only to generate the manual.

```sh
cd .CyDocBuild
npm ci
npm run build
npm run check
```

Both commands write `../Documentation/`. Edit `manual/en/` first and maintain complete translations under `manual/fr/`, with matching page IDs and explicit anchors. Increment the English `revision` and the translated `sourceRevision` together once the translation is current.

Open `../Documentation/Documentation.html` directly from disk. Distribute the complete `Documentation/` directory. The generated files are rebuilt from these sources; do not edit their bundles or manifests manually. Keep private working notes in the ignored `internal/` directory.

The `assets/` directory includes the CyDoc license, copied into the generated manual. The build wrapper uses the authored `reader.html` shell for CyKive's page title and metadata, while retaining the real CyDoc data and reader bundles. The CyKive library has no dependency on the documentation build tools.
