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
            /W4 /permissive- /Zc:inline /utf-8 /fp:precise
            /wd4324
        )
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
            add_library(cysigyr_script SHARED src/script/ScriptHost.cpp)
            set_target_properties(cysigyr_script PROPERTIES
                VERSION ${PROJECT_VERSION}
                SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
                CXX_VISIBILITY_PRESET hidden
                VISIBILITY_INLINES_HIDDEN ON
            )
        else()
            add_library(cysigyr_script STATIC src/script/ScriptHost.cpp)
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
            add_library(cysigyr_cabi SHARED src/c_api/cysigyr_c.cpp)
            set_target_properties(cysigyr_cabi PROPERTIES
                VERSION ${PROJECT_VERSION}
                SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
                CXX_VISIBILITY_PRESET hidden
                VISIBILITY_INLINES_HIDDEN ON
            )
        else()
            add_library(cysigyr_cabi STATIC src/c_api/cysigyr_c.cpp)
        endif()
        add_library(CySigyr::CAbi ALIAS cysigyr_cabi)
        cysigyr_apply_compiler_flags(cysigyr_cabi)
        target_compile_definitions(cysigyr_cabi PRIVATE CYSIGYR_CABI_BUILDING=1)
        target_link_libraries(cysigyr_cabi PUBLIC CySigyr::Core)
        set_target_properties(cysigyr_cabi PROPERTIES
            EXPORT_NAME CAbi
            OUTPUT_NAME cysigyr_cabi
            DEBUG_POSTFIX d
            POSITION_INDEPENDENT_CODE ON
        )
        list(APPEND _cysigyr_export_targets cysigyr_cabi)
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

    function(cysigyr_add_test name source)
        add_executable(${name} ${source})
        cysigyr_apply_compiler_flags(${name})
        target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        target_link_libraries(${name} PRIVATE CySigyr::CySigyr)
        add_test(NAME ${name} COMMAND ${name})
        cysigyr_configure_test_env(${name})
    endfunction()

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

        if(CYSIGYR_WITH_SCRIPT_BINDINGS)
            cysigyr_add_test(cysigyr_script_contract_regression tests/ScriptContractRegression.cpp)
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
            add_test(NAME cysigyr_stripped_modes_test COMMAND cysigyr_stripped_modes_test)
            cysigyr_configure_test_env(cysigyr_stripped_modes_test)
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
        foreach(_ex IN ITEMS BasicReflectionAndInvoke HotReloadModuleScopeDemo MockScriptRuntimePlugin)
            add_executable(cysigyr_example_${_ex} examples/${_ex}.cpp)
            cysigyr_apply_compiler_flags(cysigyr_example_${_ex})
            target_link_libraries(cysigyr_example_${_ex} PRIVATE CySigyr::CySigyr)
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
