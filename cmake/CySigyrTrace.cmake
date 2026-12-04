# Optional tracing with the application's shared CyInsightLib runtime.
# OFF (the default) returns before resolving or downloading any SDK.

# cysigyr_deploy_trace_runtime(<target>): Windows has no run path; copy the trace runtime next to an executable.
function(cysigyr_deploy_trace_runtime target)
    if(WIN32 AND CYSIGYR_TRACE_ACTIVE)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:CyInsightLib::CyInsightLib> $<TARGET_FILE_DIR:${target}>)
    endif()
endfunction()

if(NOT CYSIGYR_TRACE_ACTIVE)
    return()
endif()
if(NOT TARGET CyInsightLib::CyInsightLib)
    find_package(CyInsightLib 0.1.1 CONFIG QUIET)
endif()
if(NOT TARGET CyInsightLib::CyInsightLib)
    if(NOT CYSIGYR_TRACE_FETCH)
        message(FATAL_ERROR "CYSIGYR_TRACE needs a shared CyInsightLib package or a parent-provided CyInsightLib::CyInsightLib target. Set CMAKE_PREFIX_PATH or enable CYSIGYR_TRACE_FETCH.")
    endif()
    include(FetchContent)
    FetchContent_Declare(CyInsightLib
        GIT_REPOSITORY https://github.com/MrMybal/CyInsightLib.git
        GIT_TAG bc844721f2c1be0d037cc506be4f7d0d921329a4 # v0.1.1
        GIT_SUBMODULES "")
    # Function scope keeps the dependency's choices out of the application's own options.
    function(cysigyr_provide_trace_runtime)
        if(MSVC AND NOT CMAKE_CXX_FLAGS MATCHES "/EHsc")
            # The SDK collector uses exceptions internally.
            string(APPEND CMAKE_CXX_FLAGS " /EHsc")
        endif()
        set(BUILD_SHARED_LIBS ON)
        set(CYINSIGHTLIB_ENABLED ON)
        set(CYINSIGHTLIB_BUILD_TESTS OFF)
        set(CYINSIGHTLIB_BUILD_EXAMPLE OFF)
        set(CYINSIGHTLIB_BUILD_BENCHMARK OFF)
        set(CYINSIGHTLIB_INSTALL ${CYSIGYR_INSTALL})
        FetchContent_MakeAvailable(CyInsightLib)
    endfunction()
    cysigyr_provide_trace_runtime()
endif()
if(NOT TARGET CyInsightLib::Headers)
    message(FATAL_ERROR "CyInsightLib must provide CyInsightLib::Headers; use CyInsightLib 0.1.1 or a compatible package.")
endif()
get_target_property(_cysigyr_trace_type CyInsightLib::CyInsightLib TYPE)
if(NOT _cysigyr_trace_type STREQUAL "SHARED_LIBRARY")
    message(FATAL_ERROR "CySigyr tracing requires one shared CyInsightLib runtime (BUILD_SHARED_LIBS=ON), shared with the application's other modules.")
endif()

# Only the compiled sources are instrumented: the public headers never include the SDK, so the link stays private.
foreach(_cysigyr_traced IN ITEMS cysigyr_core cysigyr_script)
    if(TARGET ${_cysigyr_traced})
        target_link_libraries(${_cysigyr_traced} PRIVATE CyInsightLib::CyInsightLib)
    endif()
endforeach()
message(STATUS "CySigyr: CyInsightLib instrumentation enabled")
