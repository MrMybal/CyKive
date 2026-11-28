---
id: quickstart
title: Integrate and save a value
description: Build CyKive, link an application and complete a binary round trip.
section: Manual
parent: overview
order: 10
revision: 1
---

## Build and link {#cmake}

Use a C++20 compiler, CMake 3.24+ and Ninja. On Windows, open an x64 Visual Studio developer terminal. From the repository root:

```sh
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCYKIVE_BUILD_EXAMPLES=ON -DCYKIVE_BUILD_CLI=ON
cmake --build build/release
cmake --install build/release --prefix build/install
```

In your application, set `CMAKE_PREFIX_PATH` to that install prefix and use:

```cmake
find_package(CyKive CONFIG REQUIRED)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE CyKive::CyKive)
```

`CyKive::CyKive` includes Core, Json and BitStream. You can link `CyKive::Core`, `CyKive::Json` or `CyKive::BitStream` individually; Json and BitStream depend on Core.

## A complete program {#example}

Save this as your application's `main.cpp`. Field ID `1` and type name `demo.Settings` become persistent identities.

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

The program returns `0` after recovering `75`. The writer produces bytes in memory; your application chooses how to store or transport them. `Result<T>::status().toString()` provides an error message when an operation fails.

## Next steps {#next}

The repository's `BasicSerialization` example adds strings, numeric vectors and JSON output. Read [serialization options](doc:serialization#options) before selecting a persistent representation, and [schema evolution](doc:versioning#identities) before changing saved types.
