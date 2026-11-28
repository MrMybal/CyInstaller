cmake_minimum_required(VERSION 3.24)

project(CyInstaller
    VERSION 0.1.0
    DESCRIPTION "Installer and updater engine for GitHub-hosted applications"
    LANGUAGES C CXX)

set(CYI_PROTOCOL_VERSION 1)

option(CYI_BUILD_TESTS "Build unit tests" ON)
option(CYI_BUILD_UI "Build cyinstall-ui.exe (CyUI interface)" ON)
option(CYI_BUILD_STUDIO "Build the Windows/Linux installer authoring application" ${CYI_BUILD_UI})
if(CYI_BUILD_STUDIO AND NOT CYI_BUILD_UI)
    message(FATAL_ERROR "CyInstallerStudio requires CYI_BUILD_UI=ON")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The installer must not depend on any installed C++ runtime.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Linux: same for libstdc++ and libgcc, whose versions differ between distributions. Only glibc
# stays shared: the oldest one the build machine has sets the oldest distribution supported
# (tools/build_linux_portable.sh builds on glibc 2.28).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_link_options(-static-libstdc++ -static-libgcc)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")


include(cmake/CompilerOptions.cmake)
include(cmake/Dependencies.cmake)
if(CYI_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(src/core)
add_subdirectory(src/cli)
if(CYI_BUILD_UI)
    add_subdirectory(src/ui)
endif()
if(CYI_BUILD_STUDIO)
    add_subdirectory(src/studio)
endif()

if(CYI_BUILD_TESTS)
    add_subdirectory(tests)
endif()
