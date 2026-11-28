# CyKive 0.1.0

[English](VERSION.md)

**Statut :** en développement · **Distribution :** sources · **C++ :** C++20 · **Licence :** [MIT](LICENSE).

## Implémentation initiale

- Sérialisation binaire, évolution des schémas, conservation des champs inconnus et migrations explicites chaînées.
- JSON/JSONC, conversions typées et dynamiques, réflexion à l'exécution, flux de bits et deltas récursifs.
- CLI et exemples optionnels, avec cibles CMake exportées.
- Manuel anglais/français généré avec **CyDoc 0.2.0**, distinct de la version **CyKive 0.1.0** du produit.

Le format binaire est en version **1**, avec les octets magiques `CYKIVE\0\x01`. Il est indépendant de la version de la bibliothèque et du `TypeSchema<T>::kVersion` de chaque application. Gardez stables les noms des types persistants et les identifiants des champs.

## Limites

- Cet arbre de sources ne fournit pas de paquets précompilés par plateforme. Les préréglages de compilation et le script Android ne prouvent pas une compatibilité avec toutes les cibles.
- La compression utilise `ICompressionCodec` ; aucune implémentation LZ4 ou Zstd n'est livrée.
- Le JSON typé écrit les flottants non finis sous forme de `null`. Utilisez la conversion dynamique du format pour préserver les informations de type binaire ; un JSON quelconque n'est pas nécessairement un document CyKive.
- Les deltas nécessitent un type, un schéma et une base compatibles ; ils ne remplacent pas les migrations de schéma.
- Les limites de lecture s'appliquent au décodage. La CLI charge son fichier d'entrée en mémoire avant le décodage.
- XXH64 détecte les altérations accidentelles ; il n'authentifie pas les documents.

Les bugs confirmés sont suivis dans les [issues GitHub](https://github.com/MrMybal/CyKive/issues) ; ce fichier n'en fournit pas un inventaire détaillé.
