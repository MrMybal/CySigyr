cmake_minimum_required(VERSION 3.24)

# Single source of truth for the version: include/cysigyr/core/Version.h
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/include/cysigyr/core/Version.h" _cysigyr_version_lines
     REGEX "^#define CYSIGYR_VERSION_(MAJOR|MINOR|PATCH) [0-9]+$")
foreach(_line IN LISTS _cysigyr_version_lines)
    if(_line MATCHES "^#define CYSIGYR_VERSION_(MAJOR|MINOR|PATCH) ([0-9]+)$")
        set(_cysigyr_version_${CMAKE_MATCH_1} ${CMAKE_MATCH_2})
    endif()
endforeach()

project(CySigyr
    VERSION ${_cysigyr_version_MAJOR}.${_cysigyr_version_MINOR}.${_cysigyr_version_PATCH}
    DESCRIPTION "Standalone C++20 unified reflection and language-agnostic multi-runtime scripting contract library for Cyngine"
    HOMEPAGE_URL "https://github.com/MrMybal/CySigyr"
    LANGUAGES C CXX
)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# ---------------------------------------------------------------------------
# Feature & compile-out options
# ---------------------------------------------------------------------------
option(CYSIGYR_ENABLED "Enable CySigyr runtime reflection (OFF compiles all CYSIGYR_REFLECT macros out completely)" ON)
option(CYSIGYR_WITH_EDITOR_META "Include editor metadata (categories, tooltips, UI ranges)" ON)
option(CYSIGYR_WITH_SCRIPT_BINDINGS "Include MethodMeta/SignalMeta thunks and scripting bindings" ON)
option(CYSIGYR_WITH_SERIALIZATION_META "Include serialization version/migration metadata" ON)

option(CYSIGYR_WITH_CYSKALYR "Optional native CySkalyr math type registrations (OFF by default)" OFF)
option(CYSIGYR_WITH_CYKIVE "Optional CyKive schema bridge (OFF by default)" OFF)
option(CYSIGYR_BUILD_CABI "Build CySigyr::CAbi pure-C ABI target" ON)
option(CYSIGYR_BUILD_SHARED "Build CySigyr runtime libraries as shared libraries (DLL/.so/.dylib)" ${BUILD_SHARED_LIBS})

option(CYSIGYR_BUILD_TESTS "Build CySigyr contract and regression tests" OFF)
option(CYSIGYR_BUILD_MEASUREMENTS "Build CySigyr performance measurements" OFF)
option(CYSIGYR_BUILD_EXAMPLES "Build CySigyr example programs" OFF)
option(CYSIGYR_SANITIZE_ADDRESS "Build with AddressSanitizer (+ UBSan where supported)" OFF)
option(CYSIGYR_WARNINGS_AS_ERRORS "Treat compiler warnings as errors for CySigyr targets" OFF)
option(CYSIGYR_INSTALL "Generate install and find_package(CySigyr) export rules" ${PROJECT_IS_TOP_LEVEL})
option(CYSIGYR_TRACE "Instrument CySigyr with the application's shared CyInsightLib runtime" OFF)
option(CYSIGYR_TRACE_FETCH "Fetch CyInsightLib 0.1.1 if tracing is enabled and no target or package is available" ON)
# With CYSIGYR_ENABLED=OFF there is no compiled source to instrument: tracing stays off and needs no SDK.
if(CYSIGYR_TRACE AND CYSIGYR_ENABLED)
    set(CYSIGYR_TRACE_ACTIVE ON)
else()
    set(CYSIGYR_TRACE_ACTIVE OFF)
    if(CYSIGYR_TRACE)
        message(STATUS "CySigyr: CYSIGYR_TRACE ignored, CYSIGYR_ENABLED is OFF")
    endif()
endif()

# Module identifier of the CYSIGYR_REFLECT declarations compiled by CySigyr's own targets (tests, examples).
# Consumers set the CYSIGYR_CURRENT_MODULE_NAME definition per module themselves (docs/BuildManifest.md).
set(CYSIGYR_CURRENT_MODULE_NAME "" CACHE STRING "Default module name of CYSIGYR_REFLECT declarations in CySigyr's own targets (empty: cysigyr.default)")

# ---------------------------------------------------------------------------
# Cyngine build conditions (docs/BuildManifest.md). The engine compiles CySigyr's sources itself; these
# options reproduce its compiler options and its four build tiers in a standalone build.
# ---------------------------------------------------------------------------
option(CYSIGYR_CYNGINE_STRICT "Compile CySigyr targets with the warning, floating-point and C runtime options of Cyngine (Clang only)" OFF)
set(CYSIGYR_CYNGINE_TIER "" CACHE STRING "Reproduce a Cyngine build tier: empty, Debug, Development, Test or Shipping (implies CYSIGYR_CYNGINE_STRICT)")
set_property(CACHE CYSIGYR_CYNGINE_TIER PROPERTY STRINGS "" Debug Development Test Shipping)
if(NOT CYSIGYR_CYNGINE_TIER STREQUAL "")
    if(NOT CYSIGYR_CYNGINE_TIER MATCHES "^(Debug|Development|Test|Shipping)$")
        message(FATAL_ERROR "CYSIGYR_CYNGINE_TIER must be empty, Debug, Development, Test or Shipping (got '${CYSIGYR_CYNGINE_TIER}')")
    endif()
    if(NOT PROJECT_IS_TOP_LEVEL)
        message(FATAL_ERROR "CYSIGYR_CYNGINE_TIER is for a standalone CySigyr build only")
    endif()
    set(CYSIGYR_CYNGINE_STRICT ON)
    # The tier alone decides optimisation and NDEBUG, whatever CMAKE_BUILD_TYPE says.
    foreach(_cfg IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        set(CMAKE_CXX_FLAGS_${_cfg} "")
        set(CMAKE_C_FLAGS_${_cfg} "")
        set(CMAKE_EXE_LINKER_FLAGS_${_cfg} "")
        set(CMAKE_SHARED_LINKER_FLAGS_${_cfg} "")
    endforeach()
endif()
if(CYSIGYR_CYNGINE_STRICT AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "CYSIGYR_CYNGINE_STRICT needs Clang (clang-cl on Windows), as Cyngine does (found ${CMAKE_CXX_COMPILER_ID})")
endif()

# CYSIGYR_REFLECT uses __COUNTER__, which Clang 23 reports under -Wpedantic as a C2y extension
# (-Wc2y-extensions, an error with -Werror). __LINE__ is no substitute: two declarations on one line would
# collide. Test the positive form: Clang warns about an unknown -Wno-... only when another diagnostic fires.
set(CYSIGYR_COUNTER_WARNING_OFF "")
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag(-Wc2y-extensions CYSIGYR_HAS_WC2Y_EXTENSIONS)
    if(CYSIGYR_HAS_WC2Y_EXTENSIONS)
        set(CYSIGYR_COUNTER_WARNING_OFF -Wno-c2y-extensions)
    endif()
endif()

# ---------------------------------------------------------------------------
# Dependencies: CySokl::CySokl only (zero external third-party dependencies, zero network fetch)
# ---------------------------------------------------------------------------
if(NOT TARGET CySokl::CySokl)
    find_package(CySokl CONFIG REQUIRED)
endif()

if(CYSIGYR_WITH_CYSKALYR AND NOT TARGET CySkalyr::CySkalyr)
    find_package(CySkalyr CONFIG REQUIRED)
endif()

if(CYSIGYR_WITH_CYKIVE AND NOT TARGET CyKive::CyKive)
    find_package(CyKive CONFIG REQUIRED)
endif()

# ---------------------------------------------------------------------------
# Guard rails (aligned with CySokl)
# ---------------------------------------------------------------------------
set(_cysigyr_all_flags "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${CMAKE_BUILD_TYPE}}")
if(_cysigyr_all_flags MATCHES "-march=native|-mtune=native|-ffast-math|-Ofast|/fp:fast")
    if(PROJECT_IS_TOP_LEVEL)
        message(FATAL_ERROR "CySigyr: -march=native / -ffast-math / -Ofast / /fp:fast are forbidden")
    else()
        message(WARNING "CySigyr: parent project uses -march=native / fast-math flags")
    endif()
endif()

# ---------------------------------------------------------------------------
# Sanitizers (directory scope, never exported)
# ---------------------------------------------------------------------------
if(CYSIGYR_SANITIZE_ADDRESS)
    if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        add_compile_options(/fsanitize=address /Zi)
        add_compile_definitions(_DISABLE_STRING_ANNOTATION _DISABLE_VECTOR_ANNOTATION)
        add_link_options(/INCREMENTAL:NO /DEBUG)
        foreach(_cfg IN ITEMS CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELWITHDEBINFO)
            string(REGEX REPLACE "/RTC[1csu]+" "" ${_cfg} "${${_cfg}}")
        endforeach()
    elseif(MSVC)
        if(CMAKE_BUILD_TYPE STREQUAL "Debug")
            message(FATAL_ERROR "clang-cl ASan needs the release CRT: use RelWithDebInfo or Release")
        endif()
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all /Oy-)
        add_compile_definitions(_DISABLE_STRING_ANNOTATION _DISABLE_VECTOR_ANNOTATION)
        foreach(_cfg IN ITEMS CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELWITHDEBINFO)
            string(REGEX REPLACE "/RTC[1csu]+" "" ${_cfg} "${${_cfg}}")
        endforeach()
        get_filename_component(_cysigyr_llvm_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        file(GLOB _cysigyr_clang_rt_dirs "${_cysigyr_llvm_bin}/../lib/clang/*/lib/windows")
        if(_cysigyr_clang_rt_dirs)
            list(GET _cysigyr_clang_rt_dirs 0 CYSIGYR_CLANG_RT_DIR)
            get_filename_component(CYSIGYR_CLANG_RT_DIR "${CYSIGYR_CLANG_RT_DIR}" ABSOLUTE)
            add_link_options("/LIBPATH:${CYSIGYR_CLANG_RT_DIR}"
                             clang_rt.asan_dynamic-x86_64.lib
                             /wholearchive:clang_rt.asan_dynamic_runtime_thunk-x86_64.lib)
        endif()
    else()
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

# ---------------------------------------------------------------------------
# Compiler flags helper
# ---------------------------------------------------------------------------
function(cysigyr_apply_compiler_flags target)
    cmake_parse_arguments(ARG "C_TARGET" "" "" ${ARGN})
    if(ARG_C_TARGET)
        set_target_properties(${target} PROPERTIES
            C_STANDARD 11
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
    else()
        target_compile_features(${target} PUBLIC cxx_std_20)
        set_target_properties(${target} PROPERTIES
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
        )
    endif()

    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W4 /permissive- /Zc:inline /utf-8
            /wd4324
        )
        if(CYSIGYR_CYNGINE_STRICT)
            # Clang 23 rejects /fp:precise next to -ffp-contract=off (-Woverriding-option).
            target_compile_options(${target} PRIVATE /WX /Zi /clang:-ffp-contract=off /clang:-fno-fast-math)
            target_compile_definitions(${target} PRIVATE _ITERATOR_DEBUG_LEVEL=0)
            set_target_properties(${target} PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
            target_link_options(${target} PRIVATE /DEBUG)
        else()
            target_compile_options(${target} PRIVATE /fp:precise)
        endif()
        if(NOT ARG_C_TARGET)
            target_compile_options(${target} PRIVATE /Zc:__cplusplus /EHsc)
        endif()
        if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND NOT ARG_C_TARGET)
            target_compile_options(${target} PRIVATE -Wconversion -Wsign-conversion -Wshadow)
        endif()
        if(CYSIGYR_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -fno-fast-math
        )
        if(NOT ARG_C_TARGET)
            target_compile_options(${target} PRIVATE -Wnon-virtual-dtor -Woverloaded-virtual)
        endif()
        if(CYSIGYR_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
        if(CYSIGYR_CYNGINE_STRICT)
            target_compile_options(${target} PRIVATE -Werror -g -fno-omit-frame-pointer -ffp-contract=off)
            target_link_options(${target} PRIVATE -fuse-ld=lld)
            # Cyngine links libstdc++ into the executable. Not when a C++ shared library (CySigyr itself, the
            # trace runtime) shares the process: one copy of libstdc++ only.
            get_target_property(_type ${target} TYPE)
            if(_type STREQUAL "EXECUTABLE" AND NOT CYSIGYR_BUILD_SHARED AND NOT CYSIGYR_SANITIZE_ADDRESS
               AND NOT CYSIGYR_TRACE_ACTIVE)
                target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc)
            endif()
        endif()
    endif()
    if(CYSIGYR_COUNTER_WARNING_OFF AND NOT ARG_C_TARGET)
        target_compile_options(${target} PRIVATE ${CYSIGYR_COUNTER_WARNING_OFF})
    endif()
    if(NOT CYSIGYR_CURRENT_MODULE_NAME STREQUAL "" AND NOT ARG_C_TARGET)
        target_compile_definitions(${target} PRIVATE "CYSIGYR_CURRENT_MODULE_NAME=\"${CYSIGYR_CURRENT_MODULE_NAME}\"")
    endif()
    cysigyr_apply_cyngine_tier(${target})
endfunction()

# cysigyr_apply_cyngine_tier(<target>): optimisation and definitions of a Cyngine build tier.
function(cysigyr_apply_cyngine_tier target)
    if(CYSIGYR_CYNGINE_TIER STREQUAL "")
        return()
    endif()
    string(TOUPPER "${CYSIGYR_CYNGINE_TIER}" _tier)
    target_compile_definitions(${target} PRIVATE CYNGINE_BUILD_${_tier}=1)
    if(CYSIGYR_CYNGINE_TIER MATCHES "^(Debug|Development)$")
        target_compile_definitions(${target} PRIVATE CYNGINE_ASSERTS=1)
    else()
        target_compile_definitions(${target} PRIVATE CYNGINE_ASSERTS=0 NDEBUG)
    endif()
    if(CYSIGYR_CYNGINE_TIER STREQUAL "Debug")
        target_compile_options(${target} PRIVATE $<IF:$<BOOL:${MSVC}>,/Od,-O0>)
    elseif(CYSIGYR_CYNGINE_TIER STREQUAL "Shipping")
        # ThinLTO: the archiver must be llvm-lib / llvm-ar (the Cyngine toolchain file sets them).
        target_compile_options(${target} PRIVATE $<IF:$<BOOL:${MSVC}>,/clang:-O3,-O3> -flto=thin)
        if(NOT MSVC)
            target_link_options(${target} PRIVATE -flto=thin)
        endif()
    else()
        target_compile_options(${target} PRIVATE $<IF:$<BOOL:${MSVC}>,/O2,-O2>)
    endif()
endfunction()

# ---------------------------------------------------------------------------
# Target 1: CySigyr::Headers (INTERFACE — sufficient alone when CYSIGYR_ENABLED=0)
# ---------------------------------------------------------------------------
add_library(cysigyr_headers INTERFACE)
add_library(CySigyr::Headers ALIAS cysigyr_headers)
target_compile_features(cysigyr_headers INTERFACE cxx_std_20)
target_include_directories(cysigyr_headers
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(cysigyr_headers INTERFACE CySokl::CySokl)
# 1 when the compiled sources are instrumented (CYSIGYR_TRACE): an application can test it before its own CYI_ calls.
target_compile_definitions(cysigyr_headers INTERFACE CYSIGYR_TRACE_ENABLED=$<BOOL:${CYSIGYR_TRACE_ACTIVE}>)

# Propagate compile-out flags explicitly when disabled at project level so all consumers
# share the exact same ABI/stripping configuration. When left ON (default), Macros.h defaults
# them to 1 so dedicated compile-out tests can override them per-target without macro warnings.
if(NOT CYSIGYR_ENABLED)
    target_compile_definitions(cysigyr_headers INTERFACE CYSIGYR_ENABLED=0)
endif()
if(NOT CYSIGYR_WITH_EDITOR_META)
    target_compile_definitions(cysigyr_headers INTERFACE CYSIGYR_WITH_EDITOR_META=0)
endif()
if(NOT CYSIGYR_WITH_SCRIPT_BINDINGS)
    target_compile_definitions(cysigyr_headers INTERFACE CYSIGYR_WITH_SCRIPT_BINDINGS=0)
endif()
if(NOT CYSIGYR_WITH_SERIALIZATION_META)
    target_compile_definitions(cysigyr_headers INTERFACE CYSIGYR_WITH_SERIALIZATION_META=0)
endif()
if(CYSIGYR_WITH_CYSKALYR)
    target_compile_definitions(cysigyr_headers INTERFACE CYSIGYR_WITH_CYSKALYR=1)
    target_link_libraries(cysigyr_headers INTERFACE CySkalyr::CySkalyr)
endif()
if(CYSIGYR_WITH_CYKIVE)
    target_compile_definitions(cysigyr_headers INTERFACE CYSIGYR_WITH_CYKIVE=1)
    target_link_libraries(cysigyr_headers INTERFACE CyKive::CyKive)
endif()

set_target_properties(cysigyr_headers PROPERTIES EXPORT_NAME Headers)

set(_cysigyr_export_targets cysigyr_headers)

# ---------------------------------------------------------------------------
# Target 2: CySigyr::Core
# ---------------------------------------------------------------------------
set(CYSIGYR_CORE_SOURCES
    src/core/Version.cpp
    src/core/Variant.cpp
    src/reflect/EnumMeta.cpp
    src/reflect/MethodMeta.cpp
    src/reflect/SignalMeta.cpp
    src/reflect/TypeMeta.cpp
    src/reflect/TypeRegistry.cpp
    src/schema/SchemaExporter.cpp
)

if(CYSIGYR_ENABLED)
    if(CYSIGYR_BUILD_SHARED)
        add_library(cysigyr_core SHARED ${CYSIGYR_CORE_SOURCES})
        target_compile_definitions(cysigyr_core PUBLIC CYSIGYR_SHARED=1)
        set_target_properties(cysigyr_core PROPERTIES
            VERSION ${PROJECT_VERSION}
            SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
            CXX_VISIBILITY_PRESET hidden
            VISIBILITY_INLINES_HIDDEN ON
        )
    else()
        add_library(cysigyr_core STATIC ${CYSIGYR_CORE_SOURCES})
    endif()
    add_library(CySigyr::Core ALIAS cysigyr_core)
    cysigyr_apply_compiler_flags(cysigyr_core)
    target_compile_definitions(cysigyr_core PRIVATE CYSIGYR_CORE_BUILDING=1)
    target_link_libraries(cysigyr_core PUBLIC CySigyr::Headers)
    set_target_properties(cysigyr_core PROPERTIES
        EXPORT_NAME Core
        OUTPUT_NAME cysigyr_core
        DEBUG_POSTFIX d
        POSITION_INDEPENDENT_CODE ON
    )
    list(APPEND _cysigyr_export_targets cysigyr_core)

    # -----------------------------------------------------------------------
    # Target 3: CySigyr::ScriptContract (language-agnostic multi-runtime contract)
    # -----------------------------------------------------------------------
    if(CYSIGYR_WITH_SCRIPT_BINDINGS)
        if(CYSIGYR_BUILD_SHARED)
            add_library(cysigyr_script SHARED src/script/ScriptHost.cpp src/script/ScriptDebugGate.cpp)
            set_target_properties(cysigyr_script PROPERTIES
                VERSION ${PROJECT_VERSION}
                SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
                CXX_VISIBILITY_PRESET hidden
                VISIBILITY_INLINES_HIDDEN ON
            )
        else()
            add_library(cysigyr_script STATIC src/script/ScriptHost.cpp src/script/ScriptDebugGate.cpp)
        endif()
        add_library(CySigyr::ScriptContract ALIAS cysigyr_script)
        cysigyr_apply_compiler_flags(cysigyr_script)
        target_compile_definitions(cysigyr_script PRIVATE CYSIGYR_SCRIPT_BUILDING=1)
        target_link_libraries(cysigyr_script PUBLIC CySigyr::Core)
        set_target_properties(cysigyr_script PROPERTIES
            EXPORT_NAME ScriptContract
            OUTPUT_NAME cysigyr_script
            DEBUG_POSTFIX d
            POSITION_INDEPENDENT_CODE ON
        )
        list(APPEND _cysigyr_export_targets cysigyr_script)
    endif()

    # -----------------------------------------------------------------------
    # Target 4: CySigyr::CAbi (pure C99/C11 stable ABI)
    # -----------------------------------------------------------------------
    if(CYSIGYR_BUILD_CABI)
        if(CYSIGYR_BUILD_SHARED)
            add_library(cysigyr_cabi SHARED src/c_api/cysigyr_c.cpp src/c_api/cysigyr_script_c.cpp)
            set_target_properties(cysigyr_cabi PROPERTIES
                VERSION ${PROJECT_VERSION}
                SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
                CXX_VISIBILITY_PRESET hidden
                VISIBILITY_INLINES_HIDDEN ON
            )
        else()
            add_library(cysigyr_cabi STATIC src/c_api/cysigyr_c.cpp src/c_api/cysigyr_script_c.cpp)
        endif()
        add_library(CySigyr::CAbi ALIAS cysigyr_cabi)
        cysigyr_apply_compiler_flags(cysigyr_cabi)
        target_compile_definitions(cysigyr_cabi PRIVATE CYSIGYR_CABI_BUILDING=1)
        target_link_libraries(cysigyr_cabi PUBLIC CySigyr::Core)
        if(CYSIGYR_WITH_SCRIPT_BINDINGS)
            # cysigyr_script_c.h: the script host's C ABI (stubs returning NOT_SUPPORTED without script bindings).
            target_link_libraries(cysigyr_cabi PUBLIC CySigyr::ScriptContract)
        endif()
        set_target_properties(cysigyr_cabi PROPERTIES
            EXPORT_NAME CAbi
            OUTPUT_NAME cysigyr_cabi
            DEBUG_POSTFIX d
            POSITION_INDEPENDENT_CODE ON
        )
        list(APPEND _cysigyr_export_targets cysigyr_cabi)
    endif()

    # A shared library installed on Linux / macOS finds the libraries it was linked with by itself: the run path
    # of an executable does not apply to the dependencies of the libraries it loads, and a consumer linked with
    # --as-needed (GCC's default on Ubuntu) that calls no CySokl function of its own does not load CySokl
    # directly. First the library's own directory (CySigyr's libraries side by side), then the directories of
    # the shared CySokl / CySkalyr it was built against.
    if(CYSIGYR_BUILD_SHARED AND UNIX)
        if(APPLE)
            set(_cysigyr_origin "@loader_path")
        else()
            set(_cysigyr_origin "$ORIGIN")
        endif()
        foreach(_cysigyr_lib IN LISTS _cysigyr_export_targets)
            get_target_property(_cysigyr_lib_type ${_cysigyr_lib} TYPE)
            if(_cysigyr_lib_type STREQUAL "SHARED_LIBRARY")
                set_target_properties(${_cysigyr_lib} PROPERTIES
                    INSTALL_RPATH "${_cysigyr_origin}"
                    INSTALL_RPATH_USE_LINK_PATH ON)
            endif()
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# Umbrella Target: CySigyr::CySigyr
# ---------------------------------------------------------------------------
add_library(cysigyr INTERFACE)
add_library(CySigyr::CySigyr ALIAS cysigyr)
if(CYSIGYR_ENABLED)
    target_link_libraries(cysigyr INTERFACE CySigyr::Core)
    if(CYSIGYR_WITH_SCRIPT_BINDINGS)
        target_link_libraries(cysigyr INTERFACE CySigyr::ScriptContract)
    endif()
    if(CYSIGYR_BUILD_CABI)
        target_link_libraries(cysigyr INTERFACE CySigyr::CAbi)
    endif()
else()
    target_link_libraries(cysigyr INTERFACE CySigyr::Headers)
endif()
set_target_properties(cysigyr PROPERTIES EXPORT_NAME CySigyr)
list(APPEND _cysigyr_export_targets cysigyr)

# Optional CyInsightLib instrumentation of the compiled sources (CYSIGYR_TRACE).
include(cmake/CySigyrTrace.cmake)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(CYSIGYR_BUILD_TESTS)
    enable_testing()

    function(cysigyr_configure_test_env name)
        set_tests_properties(${name} PROPERTIES TIMEOUT 120)
        if(CYSIGYR_CLANG_RT_DIR)
            set_tests_properties(${name} PROPERTIES
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${CYSIGYR_CLANG_RT_DIR}")
        endif()
    endfunction()

    function(cysigyr_add_test name)
        add_executable(${name} ${ARGN})
        cysigyr_apply_compiler_flags(${name})
        target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        target_link_libraries(${name} PRIVATE CySigyr::CySigyr)
        add_test(NAME ${name} COMMAND ${name})
        cysigyr_configure_test_env(${name})
        cysigyr_deploy_trace_runtime(${name})
    endfunction()

    # A source that must not compile, and the text the compiler must say: built by the test itself, never by `all`.
    function(cysigyr_add_refusal_test name source message)
        add_library(${name} OBJECT EXCLUDE_FROM_ALL ${source})
        cysigyr_apply_compiler_flags(${name})
        add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} --build "${CMAKE_BINARY_DIR}" --config $<CONFIG> --target ${name})
        # One build at a time in the build directory.
        set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "${message}" RESOURCE_LOCK cysigyr_build_dir)
    endfunction()

    # Disabled instrumentation needs no CyInsightLib header or runtime and evaluates no argument.
    add_executable(cysigyr_trace_disabled tests/TraceDisabled.cpp)
    cysigyr_apply_compiler_flags(cysigyr_trace_disabled)
    target_compile_definitions(cysigyr_trace_disabled PRIVATE CYSIGYR_TRACE_ENABLED=0)
    add_test(NAME cysigyr_trace_disabled COMMAND cysigyr_trace_disabled)
    cysigyr_configure_test_env(cysigyr_trace_disabled)

    # 0.2.2: with CYSIGYR_TRACE_ENABLED not defined, the sources follow CYINSIGHTLIB_ENABLED (checked at compile time).
    add_executable(cysigyr_trace_follows_cyinsight tests/TraceFollowsCyInsight.cpp)
    cysigyr_apply_compiler_flags(cysigyr_trace_follows_cyinsight)
    target_compile_definitions(cysigyr_trace_follows_cyinsight PRIVATE CYINSIGHTLIB_ENABLED=0 CYSIGYR_TEST_EXPECT_TRACE=0)
    add_test(NAME cysigyr_trace_follows_cyinsight COMMAND cysigyr_trace_follows_cyinsight)
    cysigyr_configure_test_env(cysigyr_trace_follows_cyinsight)
    if(CYSIGYR_TRACE_ACTIVE)
        add_executable(cysigyr_trace_follows_cyinsight_on tests/TraceFollowsCyInsight.cpp)
        cysigyr_apply_compiler_flags(cysigyr_trace_follows_cyinsight_on)
        target_compile_definitions(cysigyr_trace_follows_cyinsight_on PRIVATE CYSIGYR_TEST_EXPECT_TRACE=1)
        target_link_libraries(cysigyr_trace_follows_cyinsight_on PRIVATE CyInsightLib::CyInsightLib)
        add_test(NAME cysigyr_trace_follows_cyinsight_on COMMAND cysigyr_trace_follows_cyinsight_on)
        cysigyr_configure_test_env(cysigyr_trace_follows_cyinsight_on)
        cysigyr_deploy_trace_runtime(cysigyr_trace_follows_cyinsight_on)
    endif()

    # Dedicated Compile-Out OFF Proof: linked ONLY to CySigyr::Headers (ZERO CySigyr::Core linkage!)
    add_executable(cysigyr_compile_out_off_test tests/CompileOutOffTest.cpp)
    cysigyr_apply_compiler_flags(cysigyr_compile_out_off_test)
    target_compile_definitions(cysigyr_compile_out_off_test PRIVATE CYSIGYR_ENABLED=0)
    target_link_libraries(cysigyr_compile_out_off_test PRIVATE CySigyr::Headers)
    add_test(NAME cysigyr_compile_out_off_test COMMAND cysigyr_compile_out_off_test)
    cysigyr_configure_test_env(cysigyr_compile_out_off_test)

    if(CYSIGYR_ENABLED)
        cysigyr_add_test(cysigyr_contracts tests/Contracts.cpp)
        cysigyr_add_test(cysigyr_reflection_regression tests/ReflectionRegression.cpp)
        cysigyr_add_test(cysigyr_hot_reload_regression tests/HotReloadModuleRegression.cpp)
        cysigyr_add_test(cysigyr_field_offset_regression tests/FieldOffsetRegression.cpp)
        # Static declarations: nothing allocated before main, registry destroyed / recreated, module removed / re-added.
        cysigyr_add_test(cysigyr_static_declaration_regression tests/StaticDeclarationRegression.cpp)
        # The same sources linked in two orders must register the same way (sorted by name, then module id).
        cysigyr_add_test(cysigyr_static_order_ab
            tests/static_order/OrderAlpha.cpp tests/static_order/OrderBeta.cpp tests/static_order/OrderMain.cpp)
        cysigyr_add_test(cysigyr_static_order_ba
            tests/static_order/OrderMain.cpp tests/static_order/OrderBeta.cpp tests/static_order/OrderAlpha.cpp)
        # CYSIGYR_CURRENT_MODULE_NAME: the module of a translation unit's CYSIGYR_REFLECT declarations.
        # 0.2: ScriptCallable / ScriptFunction, const& binding, container types, script attributes.
        cysigyr_add_test(cysigyr_callable_container_regression tests/CallableAndContainerRegression.cpp)
        cysigyr_add_test(cysigyr_module_name_regression tests/ModuleNameRegression.cpp)
        target_compile_definitions(cysigyr_module_name_regression PRIVATE
            "CYSIGYR_CURRENT_MODULE_NAME=\"tests.named_module\"")
        # 0.2.2: a method that returns cysokl::Status / cysokl::Result<T> gives the caller nothing / a T, or fails.
        cysigyr_add_test(cysigyr_method_result tests/MethodResultRegression.cpp)

        if(CYSIGYR_WITH_SCRIPT_BINDINGS)
            # Findings of the 2026-12-22 library audit (B4, B5, ...).
            cysigyr_add_test(cysigyr_audit_20261222_regression tests/Audit20261222Regression.cpp)
            # B9: a panic, which ends the process, where the call used to hang.
            foreach(where IN ITEMS parked task)
                set(name cysigyr_debug_gate_closed_from_${where})
                add_test(NAME ${name} COMMAND cysigyr_audit_20261222_regression --close-gate-from-${where})
                cysigyr_configure_test_env(${name})
                set_tests_properties(${name} PROPERTIES
                    TIMEOUT 20 PASS_REGULAR_EXPRESSION "ScriptDebugGate::close\\(\\) called from a script thread")
            endforeach()
            # A1: refused at compile time, with reflection on and off alike.
            foreach(suffix IN ITEMS "" "_off")
                cysigyr_add_refusal_test(cysigyr_refuses_view_return${suffix}
                    tests/compile_fail/ScriptFunctionViewReturn.cpp "ScriptFunction: a std::string_view return")
            endforeach()
            cysigyr_add_refusal_test(cysigyr_refuses_callable_reference
                tests/compile_fail/ReferenceToScriptFunction.cpp "CySigyr: a T& parameter needs a T")
            target_link_libraries(cysigyr_refuses_callable_reference PRIVATE CySigyr::CySigyr)
            target_link_libraries(cysigyr_refuses_view_return PRIVATE CySigyr::CySigyr)
            target_link_libraries(cysigyr_refuses_view_return_off PRIVATE CySigyr::Headers)
            target_compile_definitions(cysigyr_refuses_view_return_off PRIVATE CYSIGYR_ENABLED=0)
        endif()

        if(CYSIGYR_WITH_SCRIPT_BINDINGS)
            cysigyr_add_test(cysigyr_script_contract_regression tests/ScriptContractRegression.cpp)
            # 0.2: execution contexts, asynchronous debugging (ScriptDebugGate), diagnostics ranges, callables.
            cysigyr_add_test(cysigyr_script_extensions_regression tests/ScriptExtensionsRegression.cpp)
        endif()

        # Dedicated Stripped Modes Proof (EDITOR_META=0, SCRIPT_BINDINGS=0, SERIALIZATION_META=0)
        # Compiles Core sources privately in stripped mode so struct layout stripping is verified with 0 ODR hazard.
        if(CYSIGYR_WITH_EDITOR_META AND CYSIGYR_WITH_SCRIPT_BINDINGS AND CYSIGYR_WITH_SERIALIZATION_META)
            add_executable(cysigyr_stripped_modes_test
                tests/StrippedModesTest.cpp
                ${CYSIGYR_CORE_SOURCES}
            )
            cysigyr_apply_compiler_flags(cysigyr_stripped_modes_test)
            target_include_directories(cysigyr_stripped_modes_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
            target_compile_definitions(cysigyr_stripped_modes_test PRIVATE
                CYSIGYR_ENABLED=1
                CYSIGYR_WITH_EDITOR_META=0
                CYSIGYR_WITH_SCRIPT_BINDINGS=0
                CYSIGYR_WITH_SERIALIZATION_META=0
            )
            target_link_libraries(cysigyr_stripped_modes_test PRIVATE CySigyr::Headers)
            if(CYSIGYR_TRACE_ACTIVE)
                # The Core sources it compiles are instrumented like Core's.
                target_link_libraries(cysigyr_stripped_modes_test PRIVATE CyInsightLib::CyInsightLib)
            endif()
            add_test(NAME cysigyr_stripped_modes_test COMMAND cysigyr_stripped_modes_test)
            cysigyr_configure_test_env(cysigyr_stripped_modes_test)
            cysigyr_deploy_trace_runtime(cysigyr_stripped_modes_test)
        endif()

        if(CYSIGYR_BUILD_CABI AND CYSIGYR_WITH_SCRIPT_BINDINGS)
            add_library(cysigyr_cabi_pure_c OBJECT tests/CAbiPureCTest.c)
            cysigyr_apply_compiler_flags(cysigyr_cabi_pure_c C_TARGET)
            target_link_libraries(cysigyr_cabi_pure_c PRIVATE CySigyr::CAbi)

            add_executable(cysigyr_schema_and_cabi_regression
                tests/SchemaAndCAbiRegression.cpp
                $<TARGET_OBJECTS:cysigyr_cabi_pure_c>
            )
            cysigyr_apply_compiler_flags(cysigyr_schema_and_cabi_regression)
            target_include_directories(cysigyr_schema_and_cabi_regression PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
            target_link_libraries(cysigyr_schema_and_cabi_regression PRIVATE CySigyr::CySigyr)
            add_test(NAME cysigyr_schema_and_cabi_regression COMMAND cysigyr_schema_and_cabi_regression)
            cysigyr_configure_test_env(cysigyr_schema_and_cabi_regression)

            # Regression tests for the 2026-12 audit findings (AUDIT.md).
            cysigyr_add_test(cysigyr_audit_regression tests/AuditRegression.cpp)
        endif()

        if(CYSIGYR_BUILD_SHARED)
            add_library(cysigyr_shared_test_plugin SHARED tests/SharedModulePlugin.cpp)
            cysigyr_apply_compiler_flags(cysigyr_shared_test_plugin)
            target_link_libraries(cysigyr_shared_test_plugin PRIVATE CySigyr::Core)
            set_target_properties(cysigyr_shared_test_plugin PROPERTIES CXX_VISIBILITY_PRESET hidden)

            cysigyr_add_test(cysigyr_shared_registry_across_dlls tests/SharedRegistryAcrossDlls.cpp)
            target_link_libraries(cysigyr_shared_registry_across_dlls PRIVATE cysigyr_shared_test_plugin)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# Measurements & Examples (opt-in)
# ---------------------------------------------------------------------------
if(CYSIGYR_BUILD_MEASUREMENTS AND CYSIGYR_ENABLED AND CYSIGYR_WITH_SCRIPT_BINDINGS)
    add_executable(cysigyr_measurements tests/Measurements.cpp)
    cysigyr_apply_compiler_flags(cysigyr_measurements)
    target_link_libraries(cysigyr_measurements PRIVATE CySigyr::CySigyr)
    cysigyr_deploy_trace_runtime(cysigyr_measurements)
endif()

if(CYSIGYR_BUILD_EXAMPLES)
    # Zero-overhead compile-out example: linked ONLY to CySigyr::Headers with CYSIGYR_ENABLED=0
    add_executable(cysigyr_example_CompileOutZeroOverheadDemo examples/CompileOutZeroOverheadDemo.cpp)
    cysigyr_apply_compiler_flags(cysigyr_example_CompileOutZeroOverheadDemo)
    target_compile_definitions(cysigyr_example_CompileOutZeroOverheadDemo PRIVATE CYSIGYR_ENABLED=0)
    target_link_libraries(cysigyr_example_CompileOutZeroOverheadDemo PRIVATE CySigyr::Headers)
    if(CYSIGYR_BUILD_TESTS)
        add_test(NAME cysigyr_example_CompileOutZeroOverheadDemo COMMAND cysigyr_example_CompileOutZeroOverheadDemo)
        cysigyr_configure_test_env(cysigyr_example_CompileOutZeroOverheadDemo)
    endif()

    if(CYSIGYR_ENABLED AND CYSIGYR_WITH_SCRIPT_BINDINGS)
        foreach(_ex IN ITEMS BasicReflectionAndInvoke HotReloadModuleScopeDemo MockScriptRuntimePlugin CyInsightCapture)
            add_executable(cysigyr_example_${_ex} examples/${_ex}.cpp)
            cysigyr_apply_compiler_flags(cysigyr_example_${_ex})
            target_link_libraries(cysigyr_example_${_ex} PRIVATE CySigyr::CySigyr)
            if(_ex STREQUAL "CyInsightCapture" AND CYSIGYR_TRACE_ACTIVE)
                # The application owns the session and reads its capture back (CyInsightLib::Trace).
                find_package(Threads REQUIRED)
                target_link_libraries(cysigyr_example_${_ex} PRIVATE
                    CyInsightLib::CyInsightLib CyInsightLib::Trace Threads::Threads)
            endif()
            cysigyr_deploy_trace_runtime(cysigyr_example_${_ex})
            if(CYSIGYR_BUILD_TESTS)
                add_test(NAME cysigyr_example_${_ex} COMMAND cysigyr_example_${_ex})
                cysigyr_configure_test_env(cysigyr_example_${_ex})
            endif()
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# Install & package export: find_package(CySigyr CONFIG REQUIRED)
# ---------------------------------------------------------------------------
if(CYSIGYR_INSTALL)
    install(TARGETS ${_cysigyr_export_targets}
        EXPORT CySigyrTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )
    install(DIRECTORY include/cysigyr DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(EXPORT CySigyrTargets
        FILE CySigyrTargets.cmake
        NAMESPACE CySigyr::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CySigyr
    )
    configure_package_config_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CySigyrConfig.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/CySigyrConfig.cmake"
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CySigyr
    )
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/CySigyrConfigVersion.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/CySigyrConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/CySigyrConfigVersion.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CySigyr
    )
    install(FILES LICENSE README.md README.fr.md VERSION.md VERSION.fr.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR} OPTIONAL)
    install(DIRECTORY docs DESTINATION ${CMAKE_INSTALL_DOCDIR} OPTIONAL)
    install(DIRECTORY Documentation DESTINATION ${CMAKE_INSTALL_DOCDIR} OPTIONAL)
endif()
