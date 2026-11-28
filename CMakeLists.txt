cmake_minimum_required(VERSION 3.24)

project(CyKive
    VERSION 0.1.0
    DESCRIPTION "Standalone C++20 serialization, eternal versioning, and reflection library"
    LANGUAGES CXX
)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/SimdTargets.cmake")

option(CYKIVE_BUILD_TESTS "Build CyKive unit and regression tests" OFF)
option(CYKIVE_BUILD_MEASUREMENTS "Build CyKive performance measurement suite" OFF)
option(CYKIVE_BUILD_EXAMPLES "Build CyKive example programs" OFF)
option(CYKIVE_BUILD_CLI "Build cykive_cli command-line tool" OFF)
option(CYKIVE_SANITIZE_ADDRESS "Enable AddressSanitizer (and UBSan where supported)" OFF)

function(cykive_apply_compiler_flags TARGET_NAME)
    target_compile_features(${TARGET_NAME} PUBLIC cxx_std_20)
    set_target_properties(${TARGET_NAME} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )

    if(MSVC)
        target_compile_options(${TARGET_NAME} PRIVATE
            /W4
            /permissive-
            /Zc:__cplusplus
            /utf-8
            /fp:precise
            /wd4100
        )
        if(CYKIVE_SANITIZE_ADDRESS)
            target_compile_options(${TARGET_NAME} PUBLIC /fsanitize=address)
        endif()
    else()
        target_compile_options(${TARGET_NAME} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -Wconversion
            -Wsign-conversion
            -fno-fast-math
        )
        if(CYKIVE_SANITIZE_ADDRESS)
            target_compile_options(${TARGET_NAME} PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${TARGET_NAME} PUBLIC -fsanitize=address,undefined)
        endif()
    endif()
endfunction()

# ---------------------------------------------------------------------------
# CyKive::Core
# ---------------------------------------------------------------------------
add_library(cykive_core STATIC
    src/core/Cpu.cpp
    src/reflect/TypeRegistry.cpp
    src/versioning/MigrationRegistry.cpp
    src/versioning/SchemaTable.cpp
    src/versioning/DynamicDocument.cpp
)
add_library(CyKive::Core ALIAS cykive_core)
cykive_configure_simd_sources(cykive_core)
cykive_apply_compiler_flags(cykive_core)
target_include_directories(cykive_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# ---------------------------------------------------------------------------
# CyKive::Json
# ---------------------------------------------------------------------------
add_library(cykive_json STATIC
    src/json/JsonWriter.cpp
    src/json/JsonReader.cpp
    src/json/Convert.cpp
)
add_library(CyKive::Json ALIAS cykive_json)
cykive_apply_compiler_flags(cykive_json)
target_link_libraries(cykive_json PUBLIC cykive_core)
target_include_directories(cykive_json
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# ---------------------------------------------------------------------------
# CyKive::BitStream
# ---------------------------------------------------------------------------
add_library(cykive_bitstream STATIC
    src/bitstream/BitWriter.cpp
    src/bitstream/BitReader.cpp
)
add_library(CyKive::BitStream ALIAS cykive_bitstream)
cykive_apply_compiler_flags(cykive_bitstream)
target_link_libraries(cykive_bitstream PUBLIC cykive_core)
target_include_directories(cykive_bitstream
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# ---------------------------------------------------------------------------
# CyKive::CyKive (umbrella target)
# ---------------------------------------------------------------------------
add_library(cykive INTERFACE)
add_library(CyKive::CyKive ALIAS cykive)
target_link_libraries(cykive INTERFACE cykive_core cykive_json cykive_bitstream)

# ---------------------------------------------------------------------------
# CLI (opt-in)
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_CLI)
    add_executable(cykive_cli cli/main.cpp)
    cykive_apply_compiler_flags(cykive_cli)
    target_link_libraries(cykive_cli PRIVATE CyKive::CyKive)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_TESTS)
    enable_testing()

    function(cykive_add_test TEST_NAME SOURCE_FILE)
        add_executable(${TEST_NAME} ${SOURCE_FILE})
        cykive_apply_compiler_flags(${TEST_NAME})
        target_link_libraries(${TEST_NAME} PRIVATE CyKive::CyKive)
        add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
    endfunction()

    cykive_add_test(cykive_contracts tests/Contracts.cpp)
    cykive_add_test(cykive_reflection_regression tests/ReflectionRegression.cpp)
    cykive_add_test(cykive_binary_regression tests/BinaryRegression.cpp)
    cykive_add_test(cykive_versioning_regression tests/VersioningRegression.cpp)
    cykive_add_test(cykive_json_convert_regression tests/JsonAndConvertRegression.cpp)
    cykive_add_test(cykive_bitstream_delta_regression tests/BitStreamDeltaRegression.cpp)
    cykive_add_test(cykive_security_fuzz_regression tests/SecurityFuzzRegression.cpp)
    cykive_add_test(cykive_allocation_budgets tests/AllocationBudgets.cpp)
endif()

# ---------------------------------------------------------------------------
# Measurements (opt-in)
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_MEASUREMENTS)
    add_executable(cykive_measurements tests/Measurements.cpp)
    cykive_apply_compiler_flags(cykive_measurements)
    target_link_libraries(cykive_measurements PRIVATE CyKive::CyKive)
endif()

# ---------------------------------------------------------------------------
# Examples (opt-in)
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_EXAMPLES)
    foreach(EXAMPLE_NAME
        BasicSerialization
        SchemaEvolutionAndMigration
        InspectorReflectionDemo
        DeltaPrefabAndNetcode)
        add_executable(cykive_example_${EXAMPLE_NAME} examples/${EXAMPLE_NAME}.cpp)
        cykive_apply_compiler_flags(cykive_example_${EXAMPLE_NAME})
        target_link_libraries(cykive_example_${EXAMPLE_NAME} PRIVATE CyKive::CyKive)
    endforeach()
endif()

# ---------------------------------------------------------------------------
# Install & Package Export
# ---------------------------------------------------------------------------
install(TARGETS cykive_core cykive_json cykive_bitstream cykive
    EXPORT CyKiveTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

set_target_properties(cykive_core PROPERTIES EXPORT_NAME Core)
set_target_properties(cykive_json PROPERTIES EXPORT_NAME Json)
set_target_properties(cykive_bitstream PROPERTIES EXPORT_NAME BitStream)
set_target_properties(cykive PROPERTIES EXPORT_NAME CyKive)

install(DIRECTORY include/cykive
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(EXPORT CyKiveTargets
    FILE CyKiveTargets.cmake
    NAMESPACE CyKive::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CyKive
)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CyKiveConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/CyKiveConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CyKive
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/CyKiveConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/CyKiveConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/CyKiveConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CyKive
)

install(DIRECTORY Documentation
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)
