# CyKive 0.1.0

[English](VERSION.md)

**Statut :** en développement · **Distribution :** sources · **C++ :** C++20 · **Licence :** [MIT](LICENSE).

## Implémentation initiale

- Sérialisation binaire, évolution des schémas, conservation des champs inconnus et migrations explicites chaînées.
- JSON/JSONC, conversions typées et dynamiques, réflexion à l'exécution, flux de bits et deltas récursifs.
- CLI et exemples optionnels, avec cibles CMake exportées.
- Manuel anglais/français généré avec **CyDoc 0.2.0**, distinct de la version **CyKive 0.1.0** du produit.

Le format binaire est en version **1**, avec les octets magiques `CYKIVE\0\x01`. Il est indépendant de la version de la bibliothèque et du `TypeSchema<T>::kVersion` de chaque application. Gardez stables les noms des types persistants et les identifiants des champs.

## Performances à l'exécution et durcissement

- Le writer binaire encode en une seule passe et produit les mêmes octets qu'avant. Un `BinaryWriter` réutilisé avec `writeDocumentTo` n'alloue plus en régime établi. Sur une sauvegarde de 10 000 entités, l'écriture est environ 8 fois plus rapide et la lecture environ 5 fois. La lecture d'une struct n'alloue que pour ses propres conteneurs.
- Les deltas sont compactés au bit près, avec un en-tête d'empreinte de 32 bits. Ils ajoutent les paquets groupés (`writeDeltaHeader`/`writeDeltaBody`), la quantification facultative à partir de `.range()` et `DeltaValueCodec<T>`. **Le format des deltas a changé** : les deltas des versions précédentes ne peuvent pas être appliqués. Le format des fichiers `.cykive` ne change pas.
- Le décodage, plus strict, rejette :
  - les octets résiduels dans les blocs imbriqués ;
  - les identifiants de champ et les clés de map en double ;
  - le FieldId 0 ;
  - les versions de schéma au-delà de 32 bits ;
  - les séquences d'éléments `Null` ;
  - l'UTF-8 invalide en JSON ;
  - le JSON dynamique dont les types binaires des enfants contredisent leur conteneur.
- Les types qui partagent un `kTypeName` (versions historiques) ont chacun leur entrée de réflexion. `setField` contrôle les plages de valeurs. Effacer le bit `HasChecksum` ne désactive plus la vérification.

## Limites

- Cet arbre de sources ne fournit pas de paquets précompilés par plateforme. Les préréglages de compilation et le script Android ne prouvent pas une compatibilité avec toutes les cibles.
- La compression utilise `ICompressionCodec` ; aucune implémentation LZ4 ou Zstd n'est livrée.
- Le JSON typé écrit les flottants non finis sous forme de `null`. Utilisez la conversion dynamique du format pour préserver les informations de type binaire ; un JSON quelconque n'est pas nécessairement un document CyKive.
- Les deltas nécessitent un type, un schéma et une base compatibles ; ils ne remplacent pas les migrations de schéma.
- Les limites de lecture s'appliquent au décodage. La CLI charge son fichier d'entrée en mémoire avant le décodage.
- XXH64 détecte les altérations accidentelles ; il n'authentifie pas les documents.

Les bugs confirmés sont suivis dans les [issues GitHub](https://github.com/MrMybal/CyKive/issues) ; ce fichier n'en fournit pas un inventaire détaillé.
