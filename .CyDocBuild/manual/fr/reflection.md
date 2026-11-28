---
id: reflection
title: Inspecter les champs à l’exécution
description: Exploiter les métadonnées des schémas dans les éditeurs et outils.
section: Manuel
parent: overview
order: 40
sourceRevision: 1
---

## Enregistrer un type {#registry}

Le même `TypeSchema<T>` qui sert à la sérialisation alimente `TypeRegistry`. Après déclaration du schéma et construction de l'objet :

```cpp
auto& registry = cykive::TypeRegistry::global();
const auto& info = registry.registerType<Settings>();
auto value = cykive::TypeRegistry::getField(info, &settings, "volume");
auto status = cykive::TypeRegistry::setField(
    info, &settings, "volume", cykive::DynamicValue(uint64_t(75)));
```

Vérifiez le résultat et le statut renvoyés. Le pointeur opaque doit désigner un objet vivant du type enregistré. La réflexion ne rend pas un pointeur arbitraire sûr du point de vue du typage.

## Décrire les contrôles d'édition {#metadata}

Chaînez `.category(...)`, `.tooltip(...)`, `.range(min, max, step)` et `.flags(...)` sur les champs du schéma. Les métadonnées dynamiques regroupent l'identifiant permanent, le nom, les alias, la catégorie de valeur, le type binaire et ces indications de présentation. `info.fields` permet de parcourir les champs et leur accesseur `getDynamic`.

Les indicateurs incluent `Hidden`, `ReadOnly`, `Transient`, `Deprecated`, `Color`, `AngleDegrees`, `AssetRef`, `DeltaTrack` et `Normalized`. Votre éditeur décide de la présentation de ces indications ; CyKive ne fournit pas d'inspecteur graphique.

## Valeurs polymorphes {#polymorphism}

Enregistrez les types dérivés via `registerDerived<Base, Derived>`, `registerPolymorphicBinary<Base, Derived>` et `registerPolymorphicJson<Base, Derived>` selon les besoins. Fournissez le registre dans les options de sérialisation. L'identité persistante provient des noms des schémas, pas des noms RTTI propres aux compilateurs.
