cmake_minimum_required(VERSION 3.21)
project(ReSirenForbidden LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(PS2X_BUILD_RECOMP "Build the recompiler" ON)
option(PS2X_BUILD_RUNTIME "Build the game (needs the files made by tools/generate.py)" ON)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64|ARM64")
    include(FetchContent)
    FetchContent_Declare(sse2neon
        GIT_REPOSITORY https://github.com/DLTcollab/sse2neon.git
        GIT_TAG v1.9.1
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(sse2neon)
    include_directories(${sse2neon_SOURCE_DIR})
    add_compile_definitions(USE_SSE2NEON)
elseif(NOT MSVC)
    add_compile_options(-msse4.1)
endif()

if(NOT MSVC)
    # What the translated code takes for granted, and MSVC always does.
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-strict-aliasing> $<$<COMPILE_LANGUAGE:CXX>:-fwrapv> $<$<COMPILE_LANGUAGE:CXX>:-ffp-contract=off>)
endif()

if(PS2X_BUILD_RECOMP)
    add_subdirectory(ps2xRecomp)
endif()
if(PS2X_BUILD_RUNTIME)
    add_subdirectory(ps2xIOP)
    add_subdirectory(ps2xRuntime)
endif()
