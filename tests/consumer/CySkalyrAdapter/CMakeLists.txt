# Out-of-tree consumer of an INSTALLED CyKive package built with CYKIVE_WITH_CYSKALYR=ON
# (used by scripts/ci.py, step "cyskalyr-install", and by scripts/install_prefixes.py):
#   cmake -S tests/consumer/CySkalyrAdapter -B build/consumer-cyskalyr \
#         -DCMAKE_PREFIX_PATH="<cykive prefix>;<cyskalyr prefix>;<cysokl prefix>" \
#         [-DCYKIVE_EXPECTED_VERSION=0.4.1]
cmake_minimum_required(VERSION 3.24)
project(CyKiveCySkalyrConsumer LANGUAGES CXX)

find_package(CyKive 0.4 CONFIG REQUIRED) # finds CySkalyr 0.9+ (and CySokl) through find_dependency
if(NOT TARGET CyKive::CySkalyr OR NOT TARGET CySkalyr::CySkalyr)
    message(FATAL_ERROR "CyKive::CySkalyr / CySkalyr::CySkalyr missing: was CyKive installed with CYKIVE_WITH_CYSKALYR=ON?")
endif()
# The version the package announces to CMake must be the one being installed.
if(DEFINED CYKIVE_EXPECTED_VERSION AND NOT CyKive_VERSION VERSION_EQUAL CYKIVE_EXPECTED_VERSION)
    message(FATAL_ERROR "the CyKive package announces ${CyKive_VERSION}, expected ${CYKIVE_EXPECTED_VERSION}")
endif()
message(STATUS "Found CyKive ${CyKive_VERSION} at ${CyKive_DIR}, CySkalyr ${CySkalyr_VERSION} at ${CySkalyr_DIR}")

add_executable(cykive_cyskalyr_consumer main.cpp)
target_link_libraries(cykive_cyskalyr_consumer PRIVATE CyKive::CyKive CyKive::CySkalyr)
# main.cpp checks that the installed headers (cykive/core/Version.h) carry the same version.
target_compile_definitions(cykive_cyskalyr_consumer PRIVATE
    CYKIVE_CMAKE_VERSION_MAJOR=${CyKive_VERSION_MAJOR}
    CYKIVE_CMAKE_VERSION_MINOR=${CyKive_VERSION_MINOR}
    CYKIVE_CMAKE_VERSION_PATCH=${CyKive_VERSION_PATCH}
    CYKIVE_CMAKE_VERSION="${CyKive_VERSION}"
    CYSKALYR_CMAKE_VERSION="${CySkalyr_VERSION}")
# The installed headers must stay warning-free in demanding consumer projects.
if(MSVC)
    target_compile_options(cykive_cyskalyr_consumer PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(cykive_cyskalyr_consumer PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()
