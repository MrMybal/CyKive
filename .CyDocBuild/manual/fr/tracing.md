---
id: tracing
title: Déboguer avec CyInsightLib
description: Capturer les durées, volumes et erreurs de CyKive dans une session détenue par l’application.
section: Manuel
parent: overview
order: 65
sourceRevision: 2
---

## Activer le suivi {#build}

`CYKIVE_TRACE` vaut `OFF` par défaut : une compilation ordinaire ne récupère pas CyInsightLib, ne lie pas son runtime et n'évalue pas les arguments d'instrumentation. Pour instrumenter CyKive et ses templates publics :

```sh
cmake -S . -B build/trace -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCYKIVE_TRACE=ON -DCYKIVE_BUILD_CLI=ON
cmake --build build/trace
```

La compilation réutilise une cible `CyInsightLib::CyInsightLib` existante ou un paquet installé. Sinon, elle récupère la révision `bc844721f2c1be0d037cc506be4f7d0d921329a4` du [dépôt privé CyInsightLib](https://github.com/MrMybal/CyInsightLib). Utilisez votre gestionnaire d'identifiants Git. `FETCHCONTENT_SOURCE_DIR_CYINSIGHTLIB` peut désigner une copie locale de cette révision pour compiler hors ligne.

Seules les cibles CyKive reçoivent ces réglages. Cette intégration n'instrumente ni CySkalyr, ni CySokl, ni les bibliothèques de compression. Le runtime récupéré est partagé, avec un seul runtime par processus.

## Capturer une commande CLI {#cli}

```sh
cykive_cli --trace inspect.cytrace inspect save.cykive
cykive_cli --trace convert.cytrace to-json save.cykive save.json
```

Placez `--trace` avant la commande dans une compilation instrumentée. Sans cette option, la CLI ne démarre aucune session et n'ouvre aucun fichier de trace. Si le suivi ne peut pas démarrer, elle signale l'erreur et exécute tout de même la commande, en conservant son code de retour.

## Laisser l'application posséder la session {#session}

Liez votre application à `CyKive::CyKive` ou à ses cibles de composants. Les règles exportées `CyKive::Trace` propagent le mode et le runtime commun aux appelants des templates instrumentés. Utilisez le même mode pour toutes les unités de compilation qui instancient ces en-têtes.

Dans une compilation instrumentée, entourez l'[exemple Settings du démarrage rapide](doc:quickstart#example) avec :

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

Vérifiez `tracing` et `bytes` séparément. Un `config.file` vide active uniquement le direct. Appelez `Read()` depuis le thread de contrôle ou d'interface, hors du travail mesuré ; avec `background_thread=false`, appelez explicitement `Pump()`. Fermez les portées mesurées et rejoignez les threads avant l'arrêt. Gardez les modules contenant des descripteurs de trace chargés jusque-là, et ne gérez jamais de session dans `DllMain`. La bibliothèque ne crée aucune session et ne choisit aucun fichier.

Un paquet CyKive instrumenté installé recherche le paquet CyInsightLib commun. Le SDK récupéré est installé à côté de CyKive ; un fournisseur existant doit être déployé séparément. Les cibles CLI/tests Windows copient la DLL du runtime partagé à côté d'elles. Les autres applications doivent également la déployer. Sous Linux/Android, le paquetage doit résoudre le même runtime via les chemins du chargeur de l'application. Consultez le [guide d'intégration](https://github.com/MrMybal/CyInsightLib/blob/bc844721f2c1be0d037cc506be4f7d0d921329a4/docs/Integration.md).

## Opérations enregistrées {#events}

Les portées `CyKive.*` couvrent les lectures/écritures binaires et JSON typées, les documents dynamiques et leur comparaison, les migrations, les accès dynamiques aux champs, les deltas et les snapshots. Les métriques en octets décrivent les entrées et les sorties réussies. `CyKive.Errors` et `CyKive.Error` enregistrent les appels à `Status::error`, y compris les rejets attendus d'entrées invalides.

L'instrumentation active ajoute un coût ; `OFF` supprime ces appels. Vérifiez les diagnostics d'événements perdus de CyInsightLib avant de considérer une capture comme complète.
