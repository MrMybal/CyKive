---
id: overview
title: CyKive
description: Choisir un parcours pour la persistance, l’inspection ou les mises à jour différentielles.
section: Manuel
order: 0
sourceRevision: 4
---

## Un schéma, plusieurs usages {#workflows}

CyKive 0.4.0 est une bibliothèque C++20 autonome pour les développeurs de systèmes de sauvegarde, de configurations éditables, d'outils de ressources ou de synchronisation d'état. Déclarez une seule fois un `TypeSchema<T>` stable, puis exploitez ses identifiants de champs et métadonnées dans votre application.

```diagram
{"type":"flow","title":"Données pilotées par le schéma","description":"Le schéma d’un type alimente la persistance et les outils à l’exécution.","nodes":[{"id":"schema","label":"TypeSchema<T>","x":0,"y":80},{"id":"storage","label":"Binaire / JSON","x":260,"y":0},{"id":"tools","label":"Réflexion / Delta","x":260,"y":160}],"edges":[{"from":"schema","to":"storage"},{"from":"schema","to":"tools"}]}
```

## Pour commencer {#start}

- [Intégrer et sérialiser une valeur](doc:quickstart#example).
- [Choisir le binaire, JSON ou la conversion dynamique](doc:serialization#formats).
- [Faire évoluer les données persistantes](doc:versioning#identities).
- [Inspecter les champs à l'exécution](doc:reflection#registry).
- [Encoder les snapshots et leurs changements](doc:bitstream#deltas).
- [Utiliser l'outil en ligne de commande](doc:cli#commands).
- [Capturer les durées et erreurs avec CyInsightLib](doc:tracing#build).
- [Consulter les points d'entrée publics](doc:api#entry-points) ou [résoudre une erreur](doc:troubleshooting#errors).

## Versions et responsabilités {#versions}

La version de la bibliothèque, la version **1** du format binaire et les versions des schémas applicatifs sont indépendantes. Gardez stables le nom du type et les identifiants des champs persistants. Les migrations explicites fournissent les conversions propres à l'application ; la compatibilité n'est pas automatique pour tout changement structurel.

CyKive n'impose aucune bibliothèque externe. La compression est un codec optionnel fourni par l'application. Le lecteur documentaire séparé utilise CyDoc **0.2.0**. CyKive et CyDoc conservent leurs notices MIT respectives.
