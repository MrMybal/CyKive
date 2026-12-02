# Instrument only CyKive targets. Never change directory-wide definitions or dependency options.
option(CYKIVE_TRACE "Enable CyInsightLib instrumentation in CyKive" OFF)

add_library(cykive_trace INTERFACE)
add_library(CyKive::Trace ALIAS cykive_trace)
set_target_properties(cykive_trace PROPERTIES EXPORT_NAME Trace)
target_compile_definitions(cykive_trace INTERFACE CYKIVE_TRACE_ENABLED=$<BOOL:${CYKIVE_TRACE}>)

if(CYKIVE_TRACE)
    if(NOT TARGET CyInsightLib::CyInsightLib)
        find_package(CyInsightLib 0.1.0 CONFIG QUIET)
    endif()
    if(NOT TARGET CyInsightLib::CyInsightLib)
        include(FetchContent)
        FetchContent_Declare(CyInsightLib
            GIT_REPOSITORY https://github.com/MrMybal/CyInsightLib.git
            GIT_TAG fc67532b4e4d4a848820e537b594ccb003ef3895
            GIT_SUBMODULES "")
        function(cykive_provide_insight)
            set(BUILD_SHARED_LIBS ON)
            set(CYINSIGHTLIB_ENABLED ON)
            set(CYINSIGHTLIB_BUILD_TESTS OFF)
            set(CYINSIGHTLIB_BUILD_EXAMPLE OFF)
            set(CYINSIGHTLIB_BUILD_BENCHMARK OFF)
            # A traced installed CyKive package needs the common runtime package as well.
            set(CYINSIGHTLIB_INSTALL ON)
            FetchContent_MakeAvailable(CyInsightLib)
        endfunction()
        cykive_provide_insight()
    endif()
    if(NOT TARGET CyInsightLib::Headers)
        message(FATAL_ERROR "CyInsightLib must provide both its Headers and CyInsightLib targets")
    endif()
    target_link_libraries(cykive_trace INTERFACE
        $<BUILD_INTERFACE:CyInsightLib::Headers>
        $<BUILD_INTERFACE:CyInsightLib::CyInsightLib>
        # Installed providers are resolved after find_dependency in CyKiveConfig.cmake.
        # The parent application's build-only SDK can keep its own installation disabled.
        $<INSTALL_INTERFACE:$<TARGET_NAME_IF_EXISTS:CyInsightLib::Headers>>
        $<INSTALL_INTERFACE:$<TARGET_NAME_IF_EXISTS:CyInsightLib::CyInsightLib>>)
endif()

function(cykive_deploy_trace_runtime target)
    if(WIN32 AND CYKIVE_TRACE)
        get_target_property(runtime_type CyInsightLib::CyInsightLib TYPE)
        if(runtime_type STREQUAL "SHARED_LIBRARY")
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:CyInsightLib::CyInsightLib> $<TARGET_FILE_DIR:${target}>
                VERBATIM)
        endif()
    endif()
endfunction()
