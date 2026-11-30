# Out-of-tree consumer of an INSTALLED CyKive package built with CYKIVE_WITH_CYSKALYR=ON
# (used by scripts/ci.py, step "cyskalyr-install", and by scripts/install_prefixes.py):
#   cmake -S tests/consumer/CySkalyrAdapter -B build/consumer-cyskalyr \
#         -DCMAKE_PREFIX_PATH="<cykive prefix>;<cyskalyr prefix>;<cysokl prefix>"
cmake_minimum_required(VERSION 3.24)
project(CyKiveCySkalyrConsumer LANGUAGES CXX)

find_package(CyKive CONFIG REQUIRED) # finds CySkalyr (and CySokl) through find_dependency
if(NOT TARGET CyKive::CySkalyr OR NOT TARGET CySkalyr::CySkalyr)
    message(FATAL_ERROR "CyKive::CySkalyr / CySkalyr::CySkalyr missing: was CyKive installed with CYKIVE_WITH_CYSKALYR=ON?")
endif()
message(STATUS "Found CyKive ${CyKive_VERSION} at ${CyKive_DIR}, CySkalyr ${CySkalyr_VERSION} at ${CySkalyr_DIR}")

add_executable(cykive_cyskalyr_consumer main.cpp)
target_link_libraries(cykive_cyskalyr_consumer PRIVATE CyKive::CyKive CyKive::CySkalyr)
# The installed headers must stay warning-free in demanding consumer projects.
if(MSVC)
    target_compile_options(cykive_cyskalyr_consumer PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(cykive_cyskalyr_consumer PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()
