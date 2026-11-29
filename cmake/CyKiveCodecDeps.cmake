# Resolves the optional compression libraries used by CyKive::Lz4 / CyKive::Zstd.
#
# Used both while building CyKive and by the installed CyKiveConfig.cmake, so that exported
# targets only ever reference the stable names CyKiveDeps::LZ4 and CyKiveDeps::Zstd (never an
# absolute library path or a package-specific target name).
#
# Resolution order: the library's own CMake package (find_package(<pkg> CONFIG)), then
# find_path / find_library. Hints: LZ4_ROOT / ZSTD_ROOT or CMAKE_PREFIX_PATH.

include_guard(GLOBAL)

# Honor the LZ4_ROOT / ZSTD_ROOT hints in find_package() without a CMP0144 developer warning
# (macros below record the policy settings in effect where they are defined).
if(POLICY CMP0144)
    cmake_policy(SET CMP0144 NEW)
endif()

function(_cykive_pick_first_target OUT_VAR)
    foreach(candidate IN LISTS ARGN)
        if(TARGET ${candidate})
            set(${OUT_VAR} ${candidate} PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${OUT_VAR} "" PARENT_SCOPE)
endfunction()

# cykive_find_lz4(): defines CyKiveDeps::LZ4 and sets CyKive_LZ4_FOUND in the caller scope.
macro(cykive_find_lz4)
    if(NOT TARGET CyKiveDeps::LZ4)
        set(_cykive_lz4_target "")
        find_package(lz4 CONFIG QUIET)
        if(lz4_FOUND)
            _cykive_pick_first_target(_cykive_lz4_target LZ4::lz4 lz4::lz4 LZ4::lz4_shared LZ4::lz4_static)
        endif()
        if(_cykive_lz4_target)
            add_library(CyKiveDeps::LZ4 INTERFACE IMPORTED)
            set_target_properties(CyKiveDeps::LZ4 PROPERTIES INTERFACE_LINK_LIBRARIES "${_cykive_lz4_target}")
        else()
            find_path(CYKIVE_LZ4_INCLUDE_DIR NAMES lz4.h lz4hc.h HINTS ${LZ4_ROOT} PATH_SUFFIXES include)
            find_library(CYKIVE_LZ4_LIBRARY NAMES lz4 liblz4 lz4_static liblz4_static HINTS ${LZ4_ROOT} PATH_SUFFIXES lib)
            if(CYKIVE_LZ4_INCLUDE_DIR AND CYKIVE_LZ4_LIBRARY)
                add_library(CyKiveDeps::LZ4 UNKNOWN IMPORTED)
                set_target_properties(CyKiveDeps::LZ4 PROPERTIES
                    IMPORTED_LOCATION "${CYKIVE_LZ4_LIBRARY}"
                    INTERFACE_INCLUDE_DIRECTORIES "${CYKIVE_LZ4_INCLUDE_DIR}")
            endif()
        endif()
        unset(_cykive_lz4_target)
    endif()
    if(TARGET CyKiveDeps::LZ4)
        set(CyKive_LZ4_FOUND TRUE)
    else()
        set(CyKive_LZ4_FOUND FALSE)
    endif()
endmacro()

# cykive_find_zstd(): defines CyKiveDeps::Zstd and sets CyKive_ZSTD_FOUND in the caller scope.
macro(cykive_find_zstd)
    if(NOT TARGET CyKiveDeps::Zstd)
        set(_cykive_zstd_target "")
        find_package(zstd CONFIG QUIET)
        if(zstd_FOUND)
            _cykive_pick_first_target(_cykive_zstd_target
                zstd::libzstd zstd::libzstd_shared zstd::libzstd_static zstd::zstd)
        endif()
        if(_cykive_zstd_target)
            add_library(CyKiveDeps::Zstd INTERFACE IMPORTED)
            set_target_properties(CyKiveDeps::Zstd PROPERTIES INTERFACE_LINK_LIBRARIES "${_cykive_zstd_target}")
        else()
            find_path(CYKIVE_ZSTD_INCLUDE_DIR NAMES zstd.h HINTS ${ZSTD_ROOT} PATH_SUFFIXES include)
            # lib/ for usual installs; dll/ (import library) and static/ for the official win64 zip.
            find_library(CYKIVE_ZSTD_LIBRARY NAMES zstd libzstd zstd_static libzstd_static
                HINTS ${ZSTD_ROOT} PATH_SUFFIXES lib dll static)
            if(CYKIVE_ZSTD_INCLUDE_DIR AND CYKIVE_ZSTD_LIBRARY)
                add_library(CyKiveDeps::Zstd UNKNOWN IMPORTED)
                set_target_properties(CyKiveDeps::Zstd PROPERTIES
                    IMPORTED_LOCATION "${CYKIVE_ZSTD_LIBRARY}"
                    INTERFACE_INCLUDE_DIRECTORIES "${CYKIVE_ZSTD_INCLUDE_DIR}")
            endif()
        endif()
        unset(_cykive_zstd_target)
    endif()
    if(TARGET CyKiveDeps::Zstd)
        set(CyKive_ZSTD_FOUND TRUE)
    else()
        set(CyKive_ZSTD_FOUND FALSE)
    endif()
endmacro()
