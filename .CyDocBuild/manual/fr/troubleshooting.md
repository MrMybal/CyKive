---
id: troubleshooting
title: Résoudre une erreur
description: Diagnostiquer les échecs de configuration, de format, de migration et de décodage.
section: Manuel
parent: overview
order: 90
sourceRevision: 1
---

## Erreurs des opérations {#errors}

Commencez par `Status::toString()` ou `Result<T>::status().toString()`. Préservez le code d'erreur et le chemin du champ dans les diagnostics de votre application.

| Symptôme | Vérification et solution |
| --- | --- |
| CMake ne trouve pas CyKive | Installez la bibliothèque et faites pointer `CMAKE_PREFIX_PATH` vers le préfixe d'installation, pas vers les sources ou les en-têtes. |
| `InvalidMagic` / `UnsupportedVersion` | Confirmez que l'entrée est un document CyKive utilisant la version attendue du format. |
| `ChecksumMismatch` / `UnexpectedEof` | Contrôlez la taille, le transfert et la présence de toute la charge utile ; récupérez un original intact au lieu d'ignorer les erreurs d'intégrité. |
| `TypeMismatch` | Faites correspondre le nom persistant du schéma cible au type racine stocké. |
| `MigrationNotFound` | Fournissez le registre, enregistrez le chemin complet des versions et attachez les décodeurs historiques pour une entrée JSON. |
| `MigrationCycleDetected` / `MigrationGapDetected` | Corrigez la chaîne de conversions enregistrée et relancez `validate()`. |
| `DepthLimitExceeded` / `AllocationLimitExceeded` | Vérifiez les données et les limites applicatives ; n'augmentez que la limite nécessaire à une entrée légitime. |
| JSONC refusé | Activez séparément les commentaires et les virgules finales dans `JsonReadOptions`. |
| La CLI `to-bin` refuse le JSON | Utilisez le JSON dynamique produit par `to-json` ; le JSON applicatif ordinaire demande un parcours avec schéma typé. |
| Échec du delta ou valeurs reconstruites inattendues | Vérifiez le type, le schéma et la base exacte, puis le transport et l'ordre dans votre application. |

## Navigation dans le manuel {#manual}

Ouvrez `Documentation.html` avec son dossier `DocData/` complet. Choisissez l'anglais ou le français dans le sélecteur de langue. Recherchez une tâche ou un nom d'API ; Ctrl+K ouvre la recherche. L'arbre regroupe les pages enfants sous leurs rubriques parentes.

Si la lecture locale échoue après copie, rétablissez tout le dossier généré sans modifier les chemins relatifs. L'affichage du code HTML par le dépôt n'est pas le lecteur du manuel.
