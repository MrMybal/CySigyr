# Consumer of an installed CySigyr package: validate.py and install_prefixes.py configure it against a prefix
# (CMAKE_PREFIX_PATH = CySigyr prefix;CyKive;CySkalyr;CySokl prefixes) and run both programs.
cmake_minimum_required(VERSION 3.24)
project(CySigyrConsumer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The package must announce the version of the checkout it was built from.
set(CYSIGYR_EXPECTED_VERSION "" CACHE STRING "Version the installed CySigyr package must announce (empty: any)")
if(CYSIGYR_EXPECTED_VERSION)
    find_package(CySigyr ${CYSIGYR_EXPECTED_VERSION} EXACT CONFIG REQUIRED)
else()
    find_package(CySigyr CONFIG REQUIRED)
endif()

include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-Wc2y-extensions CYSIGYR_CONSUMER_HAS_C2Y_WARNING)

add_executable(cysigyr_consumer main.cpp)
target_link_libraries(cysigyr_consumer PRIVATE CySigyr::CySigyr)

add_executable(cysigyr_consumer_off main_off.cpp)
target_compile_definitions(cysigyr_consumer_off PRIVATE CYSIGYR_ENABLED=0)
target_link_libraries(cysigyr_consumer_off PRIVATE CySigyr::Headers)

foreach(_target cysigyr_consumer cysigyr_consumer_off)
    if(MSVC)
        target_compile_options(${_target} PRIVATE /W4 /WX)
    else()
        target_compile_options(${_target} PRIVATE -Wall -Wextra -Werror)
    endif()
    # CYSIGYR_REFLECT uses __COUNTER__ (docs/BuildManifest.md, "Compiler warnings").
    if(CYSIGYR_CONSUMER_HAS_C2Y_WARNING)
        target_compile_options(${_target} PRIVATE -Wno-c2y-extensions)
    endif()
endforeach()
