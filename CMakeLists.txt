cmake_minimum_required(VERSION 3.24)

project(CyKive
    VERSION 0.4.1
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
option(CYKIVE_FORCE_PORTABLE_ENDIAN "Test-only: disable little-endian memcpy fast paths to exercise the big-endian code paths" OFF)
# Optional compression codecs (external libraries; the core libraries never depend on them)
option(CYKIVE_WITH_LZ4 "Build the optional CyKive::Lz4 codec target (requires liblz4)" OFF)
option(CYKIVE_WITH_ZSTD "Build the optional CyKive::Zstd codec target (requires libzstd)" OFF)
# Optional CySkalyr schema adapter (canonical TypeSchema specializations for cyskalyr:: maths types)
option(CYKIVE_WITH_CYSKALYR "Build the optional CyKive::CySkalyr schema adapter target (requires CySkalyr 0.9)" OFF)
option(CYKIVE_BUILD_BENCHMARKS "Build the game-oriented benchmark (bench/GameBench.cpp)" OFF)
option(CYKIVE_BUILD_LIBFUZZER "Build the libFuzzer target (Clang only)" OFF)
if(CYKIVE_BUILD_LIBFUZZER)
    # libFuzzer instruments with ASan; the library must be built with the same sanitizer.
    set(CYKIVE_SANITIZE_ADDRESS ON CACHE BOOL "Enable AddressSanitizer (and UBSan where supported)" FORCE)
endif()
if(CYKIVE_BUILD_LIBFUZZER AND WIN32 AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    # The Windows libFuzzer runtime is built against the static CRT; every target must match.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
endif()

# Cyngine build conditions (docs/BuildManifest.md). The engine compiles CyKive's sources itself;
# these options reproduce its compiler options and its four build tiers in a standalone build.
option(CYKIVE_CYNGINE_STRICT "Compile CyKive targets with the warning, floating-point and C runtime options of Cyngine (Clang only)" OFF)
set(CYKIVE_CYNGINE_TIER "" CACHE STRING "Reproduce a Cyngine build tier: empty, Debug, Development, Test or Shipping (implies CYKIVE_CYNGINE_STRICT)")
set_property(CACHE CYKIVE_CYNGINE_TIER PROPERTY STRINGS "" Debug Development Test Shipping)
if(NOT CYKIVE_CYNGINE_TIER STREQUAL "")
    if(NOT CYKIVE_CYNGINE_TIER MATCHES "^(Debug|Development|Test|Shipping)$")
        message(FATAL_ERROR "CYKIVE_CYNGINE_TIER must be empty, Debug, Development, Test or Shipping (got '${CYKIVE_CYNGINE_TIER}')")
    endif()
    if(NOT PROJECT_IS_TOP_LEVEL)
        message(FATAL_ERROR "CYKIVE_CYNGINE_TIER is for a standalone CyKive build only")
    endif()
    if(CYKIVE_SANITIZE_ADDRESS OR CYKIVE_BUILD_LIBFUZZER)
        message(FATAL_ERROR "CYKIVE_CYNGINE_TIER does not combine with the sanitizers or libFuzzer")
    endif()
    set(CYKIVE_CYNGINE_STRICT ON)
    # The tier alone decides optimisation and NDEBUG, whatever CMAKE_BUILD_TYPE says.
    foreach(_cfg IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        set(CMAKE_CXX_FLAGS_${_cfg} "")
        set(CMAKE_EXE_LINKER_FLAGS_${_cfg} "")
        set(CMAKE_SHARED_LINKER_FLAGS_${_cfg} "")
    endforeach()
endif()
if(CYKIVE_CYNGINE_STRICT AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "CYKIVE_CYNGINE_STRICT needs Clang (clang-cl on Windows), as Cyngine does (found ${CMAKE_CXX_COMPILER_ID})")
endif()

# No floating-point contraction anywhere: a result must not depend on the compiler's choice to fuse.
# MSVC's /fp:precise never contracts; Clang and GCC need it said (Clang contracts by default).
set(CYKIVE_FP_CONTRACT_OFF "")
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    if(MSVC)
        set(CYKIVE_FP_CONTRACT_OFF /clang:-ffp-contract=off /clang:-fno-fast-math)
    else()
        set(CYKIVE_FP_CONTRACT_OFF -ffp-contract=off)
    endif()
endif()

# CyInsightLib's macros (CYI_LOG, expanded by CYKIVE_TRACE_ERROR in cykive/core/Status.h) use
# __COUNTER__, which Clang 23 reports under -Wpedantic as a C2y extension.
set(CYKIVE_COUNTER_WARNING_OFF "")
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    include(CheckCXXCompilerFlag)
    # Test the positive form: compilers accept any unknown -Wno-... silently.
    check_cxx_compiler_flag(-Wc2y-extensions CYKIVE_HAS_WC2Y_EXTENSIONS)
    if(CYKIVE_HAS_WC2Y_EXTENSIONS)
        set(CYKIVE_COUNTER_WARNING_OFF -Wno-c2y-extensions)
    endif()
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/CyKiveTrace.cmake")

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
            /bigobj
            /wd4100
        )
        if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
            # clang-cl takes its model from CYKIVE_FP_CONTRACT_OFF: Clang 23 rejects /fp:precise
            # next to -ffp-contract=off (-Woverriding-option).
            target_compile_options(${TARGET_NAME} PRIVATE /fp:precise)
        endif()
        if(CYKIVE_SANITIZE_ADDRESS)
            target_compile_options(${TARGET_NAME} PUBLIC /fsanitize=address)
        endif()
        if(CYKIVE_CYNGINE_STRICT)
            target_compile_options(${TARGET_NAME} PRIVATE /WX /Zi /EHsc)
            target_compile_definitions(${TARGET_NAME} PRIVATE _ITERATOR_DEBUG_LEVEL=0)
            set_target_properties(${TARGET_NAME} PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
            target_link_options(${TARGET_NAME} PRIVATE /DEBUG)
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
        if(CYKIVE_CYNGINE_STRICT)
            target_compile_options(${TARGET_NAME} PRIVATE -Werror -g -fno-omit-frame-pointer)
            target_link_options(${TARGET_NAME} PRIVATE -fuse-ld=lld)
            # Cyngine links libstdc++ into the executable; not when the shared trace runtime (another
            # C++ shared library) shares the process: one copy of libstdc++ only.
            get_target_property(_type ${TARGET_NAME} TYPE)
            if(_type STREQUAL "EXECUTABLE" AND NOT CYKIVE_TRACE)
                target_link_options(${TARGET_NAME} PRIVATE -static-libstdc++ -static-libgcc)
            endif()
        endif()
    endif()
    if(CYKIVE_FP_CONTRACT_OFF)
        target_compile_options(${TARGET_NAME} PRIVATE ${CYKIVE_FP_CONTRACT_OFF})
    endif()
    if(CYKIVE_COUNTER_WARNING_OFF)
        target_compile_options(${TARGET_NAME} PRIVATE ${CYKIVE_COUNTER_WARNING_OFF})
    endif()
    cykive_apply_cyngine_tier(${TARGET_NAME})
endfunction()

# cykive_apply_cyngine_tier(<target>): optimisation and definitions of a Cyngine build tier.
function(cykive_apply_cyngine_tier TARGET_NAME)
    if(CYKIVE_CYNGINE_TIER STREQUAL "")
        return()
    endif()
    string(TOUPPER "${CYKIVE_CYNGINE_TIER}" _tier)
    target_compile_definitions(${TARGET_NAME} PRIVATE CYNGINE_BUILD_${_tier}=1)
    if(CYKIVE_CYNGINE_TIER MATCHES "^(Debug|Development)$")
        target_compile_definitions(${TARGET_NAME} PRIVATE CYNGINE_ASSERTS=1)
    else()
        target_compile_definitions(${TARGET_NAME} PRIVATE CYNGINE_ASSERTS=0 NDEBUG)
    endif()
    if(CYKIVE_CYNGINE_TIER STREQUAL "Debug")
        target_compile_options(${TARGET_NAME} PRIVATE $<IF:$<BOOL:${MSVC}>,/Od,-O0>)
    elseif(CYKIVE_CYNGINE_TIER STREQUAL "Shipping")
        # ThinLTO: the archiver must be llvm-lib / llvm-ar (the Cyngine toolchain file sets them).
        target_compile_options(${TARGET_NAME} PRIVATE $<IF:$<BOOL:${MSVC}>,/clang:-O3,-O3> -flto=thin)
        if(NOT MSVC)
            target_link_options(${TARGET_NAME} PRIVATE -flto=thin)
        endif()
    else()
        target_compile_options(${TARGET_NAME} PRIVATE $<IF:$<BOOL:${MSVC}>,/O2,-O2>)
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
target_link_libraries(cykive_core PUBLIC CyKive::Trace)
cykive_configure_simd_sources(cykive_core)
cykive_apply_compiler_flags(cykive_core)
if(CYKIVE_FORCE_PORTABLE_ENDIAN)
    target_compile_definitions(cykive_core PUBLIC CYKIVE_FORCE_PORTABLE_ENDIAN=1)
endif()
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
# Optional compression codecs: CyKive::Lz4 / CyKive::Zstd (opt-in, header-only)
# ---------------------------------------------------------------------------
if(CYKIVE_WITH_LZ4 OR CYKIVE_WITH_ZSTD)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/CyKiveCodecDeps.cmake")
endif()

if(CYKIVE_WITH_LZ4)
    cykive_find_lz4()
    if(NOT CyKive_LZ4_FOUND)
        message(FATAL_ERROR "CYKIVE_WITH_LZ4=ON but liblz4 was not found (set LZ4_ROOT or CMAKE_PREFIX_PATH)")
    endif()
    add_library(cykive_lz4 INTERFACE)
    add_library(CyKive::Lz4 ALIAS cykive_lz4)
    target_link_libraries(cykive_lz4 INTERFACE cykive_core CyKiveDeps::LZ4)
    target_compile_definitions(cykive_lz4 INTERFACE CYKIVE_HAS_LZ4=1)
    set_target_properties(cykive_lz4 PROPERTIES EXPORT_NAME Lz4)
    install(TARGETS cykive_lz4 EXPORT CyKiveTargets)
endif()

if(CYKIVE_WITH_ZSTD)
    cykive_find_zstd()
    if(NOT CyKive_ZSTD_FOUND)
        message(FATAL_ERROR "CYKIVE_WITH_ZSTD=ON but libzstd was not found (set ZSTD_ROOT or CMAKE_PREFIX_PATH)")
    endif()
    add_library(cykive_zstd INTERFACE)
    add_library(CyKive::Zstd ALIAS cykive_zstd)
    target_link_libraries(cykive_zstd INTERFACE cykive_core CyKiveDeps::Zstd)
    target_compile_definitions(cykive_zstd INTERFACE CYKIVE_HAS_ZSTD=1)
    set_target_properties(cykive_zstd PROPERTIES EXPORT_NAME Zstd)
    install(TARGETS cykive_zstd EXPORT CyKiveTargets)
endif()

if(CYKIVE_WITH_LZ4 OR CYKIVE_WITH_ZSTD)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CyKiveCodecDeps.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CyKive
    )
endif()
# ---------------------------------------------------------------------------
# End optional compression codecs
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# Optional CySkalyr schema adapter: CyKive::CySkalyr (opt-in, header-only)
# include/cykive/reflect/CySkalyrAdapters.h is the only place allowed to specialize
# cykive::TypeSchema for a cyskalyr:: type.
# ---------------------------------------------------------------------------
if(CYKIVE_WITH_CYSKALYR)
    find_package(CySkalyr 0.9 CONFIG REQUIRED) # finds CySokl through find_dependency
    add_library(cykive_cyskalyr INTERFACE)
    add_library(CyKive::CySkalyr ALIAS cykive_cyskalyr)
    target_link_libraries(cykive_cyskalyr INTERFACE cykive_core CySkalyr::CySkalyr)
    target_compile_definitions(cykive_cyskalyr INTERFACE CYKIVE_HAS_CYSKALYR=1)
    set_target_properties(cykive_cyskalyr PROPERTIES EXPORT_NAME CySkalyr)
    # Exported only in this configuration; CyKiveConfig.cmake then finds CySkalyr again.
    install(TARGETS cykive_cyskalyr EXPORT CyKiveTargets)
endif()
# ---------------------------------------------------------------------------
# End optional CySkalyr schema adapter
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# CLI (opt-in)
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_CLI)
    add_executable(cykive_cli cli/main.cpp)
    cykive_apply_compiler_flags(cykive_cli)
    target_link_libraries(cykive_cli PRIVATE CyKive::CyKive)
    cykive_deploy_trace_runtime(cykive_cli)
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
        cykive_deploy_trace_runtime(${TEST_NAME})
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
    cykive_add_test(cykive_property_fuzz tests/fuzz/PropertyFuzz.cpp)
    cykive_add_test(cykive_trace_regression tests/TraceRegression.cpp)
    if(CYKIVE_TRACE)
        target_link_libraries(cykive_trace_regression PRIVATE CyInsightLib::Trace)
    endif()
    if(CYKIVE_BUILD_CLI)
        add_test(NAME cykive_trace_cli COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:cykive_cli>
            -DPROBE=$<TARGET_FILE:cykive_trace_regression>
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/trace-cli
            -DENABLED=${CYKIVE_TRACE}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/TraceCli.cmake)
    endif()
endif()

# ---------------------------------------------------------------------------
# Optional compression codecs (tests)
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_TESTS AND (CYKIVE_WITH_LZ4 OR CYKIVE_WITH_ZSTD))
    cykive_add_test(cykive_compression_codecs tests/CompressionCodecs.cpp)
    if(CYKIVE_WITH_LZ4)
        target_link_libraries(cykive_compression_codecs PRIVATE CyKive::Lz4)
    endif()
    if(CYKIVE_WITH_ZSTD)
        target_link_libraries(cykive_compression_codecs PRIVATE CyKive::Zstd)
    endif()
endif()

# ---------------------------------------------------------------------------
# Optional CySkalyr schema adapter (tests)
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_TESTS AND CYKIVE_WITH_CYSKALYR)
    cykive_add_test(cykive_cyskalyr_adapters tests/CySkalyrAdaptersRegression.cpp)
    target_link_libraries(cykive_cyskalyr_adapters PRIVATE CyKive::CySkalyr)
endif()

# ---------------------------------------------------------------------------
# Netcode helpers (header-only include/cykive/net, tests)
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_TESTS)
    cykive_add_test(cykive_net_snapshot_regression tests/NetSnapshotRegression.cpp)
endif()

# ---------------------------------------------------------------------------
# Measurements (opt-in)
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_MEASUREMENTS)
    add_executable(cykive_measurements tests/Measurements.cpp)
    cykive_apply_compiler_flags(cykive_measurements)
    target_link_libraries(cykive_measurements PRIVATE CyKive::CyKive)
    cykive_deploy_trace_runtime(cykive_measurements)
endif()

# ---------------------------------------------------------------------------
# Benchmarks and fuzzers (opt-in)
# ---------------------------------------------------------------------------
if(CYKIVE_BUILD_BENCHMARKS)
    add_executable(cykive_game_bench bench/GameBench.cpp)
    cykive_apply_compiler_flags(cykive_game_bench)
    target_link_libraries(cykive_game_bench PRIVATE CyKive::CyKive)
    cykive_deploy_trace_runtime(cykive_game_bench)
endif()

if(CYKIVE_BUILD_LIBFUZZER)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "CYKIVE_BUILD_LIBFUZZER requires Clang (-fsanitize=fuzzer)")
    endif()
    add_executable(cykive_libfuzzer tests/fuzz/LibFuzzerTargets.cpp)
    cykive_apply_compiler_flags(cykive_libfuzzer)
    target_compile_options(cykive_libfuzzer PRIVATE -fsanitize=fuzzer)
    target_link_options(cykive_libfuzzer PRIVATE -fsanitize=fuzzer)
    target_link_libraries(cykive_libfuzzer PRIVATE CyKive::CyKive)
    cykive_deploy_trace_runtime(cykive_libfuzzer)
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
        cykive_deploy_trace_runtime(cykive_example_${EXAMPLE_NAME})
    endforeach()
endif()

# ---------------------------------------------------------------------------
# Install & Package Export
# ---------------------------------------------------------------------------
install(TARGETS cykive_core cykive_json cykive_bitstream cykive cykive_trace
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
