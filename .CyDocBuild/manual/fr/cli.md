---
id: cli
title: Inspecter et convertir des fichiers
description: Utiliser cykive_cli pour l’inspection, la conversion, la validation et la comparaison sémantique.
section: Manuel
parent: serialization
order: 60
sourceRevision: 1
---

## Commandes {#commands}

Compilez avec `CYKIVE_BUILD_CLI=ON`. Pour la compilation Ninja décrite, l'exécutable est `build/release/cykive_cli` ; ajoutez `.exe` sous Windows. Remplacez les noms suivants par ceux de vos documents.

```sh
cykive_cli inspect save.cykive
cykive_cli validate save.cykive
cykive_cli to-json save.cykive save.json
cykive_cli to-bin save.json restored.cykive
cykive_cli diff save.cykive restored.cykive
```

`inspect` affiche un résumé du document. `validate` analyse le document dynamique et contrôle les données encodées. `to-json` écrit sur la sortie standard si le chemin de sortie est omis. `to-bin` attend la représentation JSON dynamique de CyKive, par exemple la sortie de `to-json`, et non un fichier JSON de configuration quelconque.

## Noms lisibles {#names}

Activez `WriteOptions::embedSchema = true` dans l'application productrice pour conserver les noms des champs et les métadonnées du schéma lors de l'inspection. Sans ces métadonnées, les champs dynamiques peuvent apparaître sous des noms numériques comme `#1`.

## Codes de retour et fichiers {#exit-codes}

| Commande | Code | Signification |
| --- | --- | --- |
| Opération réussie | `0` | Opération terminée ; `diff` n'a trouvé aucune différence |
| `validate` | `1` | La validation du document a échoué |
| `diff` | `1` | Des différences sémantiques ont été trouvées et affichées |
| Usage incorrect ou autre erreur | `2` | Consulter le message sur stderr |

Les fichiers de sortie existants sont tronqués. Choisissez une destination distincte pour conserver l'original. La CLI charge entièrement l'entrée avant le décodage ; les limites du décodage ne bornent pas cette allocation initiale. Pour un parcours applicatif borné, vérifiez la taille du fichier avant son chargement.
