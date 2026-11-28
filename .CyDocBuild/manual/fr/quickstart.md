---
id: quickstart
title: Intégrer et sauvegarder une valeur
description: Compiler CyKive, lier une application et effectuer un aller-retour binaire.
section: Manuel
parent: overview
order: 10
sourceRevision: 1
---

## Compiler et lier {#cmake}

Utilisez un compilateur C++20, CMake 3.24+ et Ninja. Sous Windows, ouvrez un terminal développeur Visual Studio x64. Depuis la racine du dépôt :

```sh
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCYKIVE_BUILD_EXAMPLES=ON -DCYKIVE_BUILD_CLI=ON
cmake --build build/release
cmake --install build/release --prefix build/install
```

Dans votre application, faites pointer `CMAKE_PREFIX_PATH` vers ce préfixe d'installation et utilisez :

```cmake
find_package(CyKive CONFIG REQUIRED)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE CyKive::CyKive)
```

`CyKive::CyKive` regroupe Core, Json et BitStream. Vous pouvez lier séparément `CyKive::Core`, `CyKive::Json` ou `CyKive::BitStream` ; Json et BitStream dépendent de Core.

## Un programme complet {#example}

Enregistrez ce code dans le `main.cpp` de votre application. L'identifiant de champ `1` et le nom de type `demo.Settings` deviennent des identités persistantes.

```cpp
#include <cykive/CyKive.h>

struct Settings { uint32_t volume = 50; };

namespace cykive {
template <> struct TypeSchema<Settings> {
    static constexpr std::string_view kTypeName = "demo.Settings";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("volume", &Settings::volume)
            .defaultValue(uint32_t(50));
    }
};
}

int main() {
    auto bytes = cykive::BinaryWriter::writeDocument(Settings{75});
    if (!bytes) return 1;
    auto loaded = cykive::BinaryReader::readDocument<Settings>(bytes.value());
    if (!loaded) return 2;
    return loaded.value().volume == 75 ? 0 : 3;
}
```

Le programme renvoie `0` après avoir récupéré `75`. L'écriture produit des octets en mémoire ; votre application choisit leur stockage ou leur transport. `Result<T>::status().toString()` fournit un message d'erreur lorsqu'une opération échoue.

## Pour continuer {#next}

L'exemple `BasicSerialization` du dépôt ajoute des chaînes, des vecteurs numériques et une sortie JSON. Consultez les [options de sérialisation](doc:serialization#options) avant de choisir une représentation persistante, puis l'[évolution des schémas](doc:versioning#identities) avant de modifier les types sauvegardés.
