<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/fr/overview">Manuel · HTML local</a><br>
      <a href="https://github.com/MrMybal/CyKive">Dépôt</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle">
      <strong>CyKive</strong><br><sub>C++20 · Binaire · JSON · BitStream</sub>
    </td>
    <td width="300" align="right" valign="top">
      <p><sub>Licence de la bibliothèque</sub><br><a href="LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.fr.md"><strong>CyKive 0.4.1</strong></a><br><strong>En développement</strong></p>
      <sub>Distribution des sources</sub>
    </td>
  </tr>
</table>

<h1 align="center">CyKive</h1>

Une **bibliothèque C++20 autonome de sérialisation, de versionnement des schémas et de réflexion**, destinée aux développeurs d'applications, de moteurs et d'outils. Une seule déclaration de schéma permet de produire des sauvegardes binaires, du JSON lisible, des migrations, une inspection dynamique et des mises à jour différentielles. La bibliothèque n'impose aucune dépendance externe.

> **En développement · 0.4.1**
>
> L'implémentation initiale est disponible sous forme de sources. Consultez les [notes de version et limites](VERSION.fr.md) avant intégration et signalez les problèmes dans le [suivi des issues](https://github.com/MrMybal/CyKive/issues).

## Utiliser CyKive

Attribuez à chaque type persistant un nom stable et à chaque champ un identifiant numérique permanent. CyKive utilise ces identifiants pour lire d'anciennes données, appliquer des valeurs par défaut et conserver les champs inconnus en option. Les chaînes de migrations explicites traitent les changements structurels nécessitant du code applicatif.

Utilisez les documents `.cykive` pour le stockage, JSON/JSONC pour les données éditables, et les flux de bits ou deltas issus des schémas pour les snapshots, prefabs et systèmes d'annulation. L'outil optionnel `cykive_cli` inspecte, valide, convertit et compare les documents sans les en-têtes de l'application. Les schémas embarqués préservent les noms des champs.

Le [manuel bilingue](Documentation/Documentation.html#/fr/overview) couvre l'intégration, un exemple C++ complet, la sérialisation, les migrations, la réflexion, les deltas, la CLI et le dépannage. Après clonage ou téléchargement du dépôt, ouvrez directement `Documentation/Documentation.html` dans un navigateur, en conservant `DocData/` à côté. L'interface du dépôt GitHub affiche le code HTML au lieu d'exécuter le lecteur.

## Fonctionnalités

- **Binaire déterministe** : en-tête little-endian de 40 octets, checksum XXH64, maps triées, tableaux numériques contigus et chemins de copie scalaire/AVX2/NEON.
- **Schémas pérennes** : `FieldId` permanents, valeurs par défaut, `UnknownFieldsBag` optionnel, conversions chaînées via `MigrationRegistry` et métadonnées `SchemaTable` embarquées en option.
- **JSON/JSONC** : lecture/écriture typée, alias, clés triées, commentaires/virgules finales configurables et représentation de conversion dynamique conservant les métadonnées du format.
- **Flux de bits et deltas** : entiers bornés, flottants quantifiés, quaternions Smallest-Three et changements récursifs par champ. Les deltas nécessitent la bonne base et le même schéma.
- **Réflexion dynamique** : métadonnées des champs et lecture/écriture via `TypeRegistry`, à partir de la même déclaration `TypeSchema<T>`.

---

## Installation

Utilisez un compilateur C++20, **CMake 3.24+** et Ninja. Sous Windows, lancez les commandes dans un terminal développeur Visual Studio x64. Le dépôt contient des préréglages CMake et un script Android pour compiler les sources localement ; il ne s'agit pas de téléchargements binaires pour ces plateformes.

```sh
git clone https://github.com/MrMybal/CyKive.git
cd CyKive
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCYKIVE_BUILD_TESTS=ON -DCYKIVE_BUILD_CLI=ON -DCYKIVE_BUILD_EXAMPLES=ON
cmake --build build/release
ctest --test-dir build/release --output-on-failure
cmake --install build/release --prefix build/install
```

## Intégrer la bibliothèque

Faites pointer `CMAKE_PREFIX_PATH` vers le préfixe d'installation, puis liez une cible exportée :

```cmake
find_package(CyKive CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE CyKive::CyKive)
```

Incluez `<cykive/CyKive.h>`, spécialisez `cykive::TypeSchema<T>`, puis appelez `BinaryWriter::writeDocument(value)` et `BinaryReader::readDocument<T>(bytes)`. Vérifiez chaque `Result` avant d'accéder à sa valeur. Le [démarrage rapide](Documentation/Documentation.html#/fr/quickstart#example) fournit un programme complet.

Liez séparément `CyKive::Core`, `CyKive::Json` ou `CyKive::BitStream` selon vos besoins. Consultez le [contrat consommateur](docs/ConsumerHandoff.md).

<details>
<summary>Options de compilation et exemples</summary>

`CYKIVE_TRACE=ON` active les durées, métriques en octets et journaux d'erreurs CyInsightLib pour CyKive uniquement. La CLI instrumentée accepte `--trace capture.cytrace` avant la commande. L'application possède la session partagée ; consultez le [guide de suivi](Documentation/Documentation.html#/fr/tracing). La compilation `OFF` par défaut ne nécessite ni en-têtes CyInsightLib, ni runtime, ni accès réseau.

Les options du produit sont désactivées par défaut : `CYKIVE_BUILD_TESTS`, `CYKIVE_BUILD_CLI`, `CYKIVE_BUILD_EXAMPLES`, `CYKIVE_BUILD_MEASUREMENTS`, `CYKIVE_BUILD_BENCHMARKS`, `CYKIVE_BUILD_LIBFUZZER` (Clang), `CYKIVE_WITH_LZ4`, `CYKIVE_WITH_ZSTD` et `CYKIVE_SANITIZE_ADDRESS`. `python scripts/ci.py` lance toutes les configurations dont la chaîne d'outils est installée (MSVC, ASan, Clang, GCC sous WSL, NDK Android, fuzzing, vérification de l'installation) et affiche un récapitulatif.

`python scripts/validate_cyngine.py` construit et teste CyKive comme le moteur Cyngine le compile (son Clang 23, ses options via `CYKIVE_CYNGINE_STRICT`, ses quatre paliers via `CYKIVE_CYNGINE_TIER`) ; le [manifeste de construction](docs/BuildManifest.md) dit ce que doit savoir un système de construction qui compile lui-même les sources.

Lancez `build/release/cykive_example_BasicSerialization` (ajoutez `.exe` sous Windows) pour un aller-retour binaire/JSON. Les autres [exemples](examples/) présentent les migrations, la réflexion et les deltas de prefabs ou de snapshots réseau.

Python 3 sert aux scripts optionnels de compilation et de validation. La compilation C++ et la lecture du manuel ne nécessitent pas Node.js. L'[outillage documentaire séparé](.CyDocBuild/README.md) utilise Node.js 22+ et fixe **CyDoc 0.2.0**.

</details>

---

## Licence

CyKive utilise la [licence MIT](LICENSE). Copyright © 2026 MrMybal CyberAlien.

| Bibliothèque · sources | Licence · texte | Utilisation / périmètre |
| --- | --- | --- |
| Bibliothèque C++ CyKive | [MIT](LICENSE) | Core, JSON, BitStream et CLI ; aucune bibliothèque tierce obligatoire à l'exécution. |
| [CyInsightLib](https://github.com/MrMybal/CyInsightLib) | [MIT](https://github.com/MrMybal/CyInsightLib/blob/bc844721f2c1be0d037cc506be4f7d0d921329a4/LICENSE) | Runtime partagé de suivi optionnel, uniquement avec `CYKIVE_TRACE=ON`. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [Notice MIT](Documentation/DocData/assets/CyDoc-LICENSE.txt) | Lecteur du manuel et génération documentaire ; indépendants de la bibliothèque C++. |
| [marked](https://github.com/markedjs/marked) | [MIT](https://github.com/markedjs/marked/blob/v17.0.6/LICENSE.md) | Compilation Markdown lors de la génération. |
| [PrismJS](https://github.com/PrismJS/prism) | [MIT](https://github.com/PrismJS/prism/blob/v1.30.0/LICENSE) | Coloration du code lors de la génération. |
| [esbuild](https://github.com/evanw/esbuild) | [MIT](https://github.com/evanw/esbuild/blob/v0.25.12/LICENSE.md) | Création du bundle du lecteur documentaire. |

Conservez les notices de licence fournies lors de la redistribution de la bibliothèque ou du manuel. Les versions exactes de l'outillage documentaire figurent dans [.CyDocBuild/package-lock.json](.CyDocBuild/package-lock.json).

## Références

- [Manuel anglais](Documentation/Documentation.html#/en/overview) · [Manuel français](Documentation/Documentation.html#/fr/overview)
- [Notes de version](VERSION.fr.md) · [Format binaire](docs/BinaryFormat.md) · [Exemples](examples/)
- [Dépôt des sources](https://github.com/MrMybal/CyKive) · [Suivi des problèmes](https://github.com/MrMybal/CyKive/issues)
