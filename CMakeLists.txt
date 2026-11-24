cmake_minimum_required(VERSION 3.24)

project(CyInstaller
    VERSION 0.1.0
    DESCRIPTION "Installer and updater engine for GitHub-hosted applications"
    LANGUAGES C CXX)

set(CYI_PROTOCOL_VERSION 1)

option(CYI_BUILD_TESTS "Build unit tests" ON)
option(CYI_BUILD_UI "Build cyinstall-ui.exe (CyUI interface)" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The installer must not depend on any installed C++ runtime.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Linux is in progress (docs/11-roadmap.md, phase 7): only the portable part of the engine is
# compiled there for now, to keep it portable.
if(NOT WIN32)
    message(WARNING "CyInstaller: Linux support is in progress; only the portable sources of the engine are compiled.")
    set(CYI_PORTABLE_ONLY ON)
    set(CYI_BUILD_UI OFF)
    set(CYI_BUILD_TESTS OFF)
endif()

include(cmake/CompilerOptions.cmake)
include(cmake/Dependencies.cmake)

add_subdirectory(src/core)
if(CYI_PORTABLE_ONLY)
    return()
endif()
add_subdirectory(src/cli)
if(CYI_BUILD_UI)
    add_subdirectory(src/ui)
endif()

if(CYI_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
