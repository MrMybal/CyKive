# Instrument only CyKive targets. Never change directory-wide definitions or dependency options.
option(CYKIVE_TRACE "Enable CyInsightLib instrumentation in CyKive" OFF)

add_library(cykive_trace INTERFACE)
add_library(CyKive::Trace ALIAS cykive_trace)
set_target_properties(cykive_trace PROPERTIES EXPORT_NAME Trace)
target_compile_definitions(cykive_trace INTERFACE CYKIVE_TRACE_ENABLED=$<BOOL:${CYKIVE_TRACE}>)

if(CYKIVE_TRACE)
    if(NOT TARGET CyInsightLib::CyInsightLib)
        find_package(CyInsightLib 0.1.1 CONFIG QUIET)
    endif()
    if(NOT TARGET CyInsightLib::CyInsightLib)
        include(FetchContent)
        FetchContent_Declare(CyInsightLib
            GIT_REPOSITORY https://github.com/MrMybal/CyInsightLib.git
            GIT_TAG bc844721f2c1be0d037cc506be4f7d0d921329a4 # v0.1.1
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

# Copies the shared trace runtime beside CyKive's executables (Windows has no run path). One copy
# for all of them: a POST_BUILD copy per executable lets parallel links write the same DLL at the
# same time ("Permission denied"). Every CyKive executable shares one output directory: the
# directory of the first one registered.
function(cykive_deploy_trace_runtime target)
    if(WIN32 AND CYKIVE_TRACE)
        get_target_property(runtime_type CyInsightLib::CyInsightLib TYPE)
        if(runtime_type STREQUAL "SHARED_LIBRARY")
            if(NOT TARGET cykive_deploy_trace_runtime)
                # $<TARGET_FILE:...> makes the copy wait for the runtime; $<TARGET_FILE_DIR:...>
                # adds no dependency on the executable (CMP0112), so there is no cycle.
                add_custom_target(cykive_deploy_trace_runtime
                    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${target}>
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        $<TARGET_FILE:CyInsightLib::CyInsightLib> $<TARGET_FILE_DIR:${target}>
                    VERBATIM)
            endif()
            add_dependencies(${target} cykive_deploy_trace_runtime)
        endif()
    endif()
endfunction()
