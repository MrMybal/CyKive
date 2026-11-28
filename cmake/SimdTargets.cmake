# Per-TU SIMD compilation helper.
# Never applies -march=native globally or -ffast-math / /fp:fast.

function(cykive_configure_simd_sources TARGET_NAME)
    set(CYKIVE_SIMD_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/simd/SimdScalar.cpp"
    )

    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|x64)$")
        list(APPEND CYKIVE_SIMD_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/simd/SimdAvx2.cpp")
        if(MSVC)
            set_source_files_properties(
                "${CMAKE_CURRENT_SOURCE_DIR}/src/simd/SimdAvx2.cpp"
                PROPERTIES COMPILE_OPTIONS "/arch:AVX2"
            )
        else()
            set_source_files_properties(
                "${CMAKE_CURRENT_SOURCE_DIR}/src/simd/SimdAvx2.cpp"
                PROPERTIES COMPILE_OPTIONS "-mavx2"
            )
        endif()
        target_compile_definitions(${TARGET_NAME} PUBLIC CYKIVE_HAS_AVX2_TU=1)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|ARM64|arm64)$")
        list(APPEND CYKIVE_SIMD_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/simd/SimdNeon.cpp")
        target_compile_definitions(${TARGET_NAME} PUBLIC CYKIVE_HAS_NEON_TU=1)
    endif()

    target_sources(${TARGET_NAME} PRIVATE ${CYKIVE_SIMD_SOURCES})
endfunction()
