# Portable sources: no direct call to the operating system (docs/01-architecture.md §3).
set(CYI_CORE_PORTABLE
    src/error.cpp
    src/text.cpp
    src/version.cpp
    src/manifest.cpp
    src/variables.cpp
    src/conditions.cpp
    src/options.cpp
    src/prompt_relay.cpp
    src/sha256.cpp
    src/archive.cpp
    src/fs_safety.cpp
    src/fs_util.cpp
    src/events.cpp
    src/state.cpp
    src/portable.cpp
    src/context.cpp
    src/glob.cpp
    src/transaction.cpp
    src/integration.cpp
    src/hooks.cpp
    src/legacy.cpp
    src/op_shared.cpp
    src/op_install.cpp
    src/op_uninstall.cpp
    src/op_maintenance.cpp
    src/signing.cpp
    src/releases.cpp
    src/update.cpp
    src/op_update.cpp
    src/prereq.cpp
    src/op_prereq.cpp
    src/release.cpp
    src/messages.cpp
    src/http_common.cpp
)

# One implementation of the system layer (sys.hpp, cyi/platform.hpp, cyi/http.hpp, setup packaging)
# per operating system.
if(WIN32)
    set(CYI_CORE_SYSTEM
        src/sys_windows.cpp
        src/platform_windows.cpp
        src/platform_query_windows.cpp
        src/process_windows.cpp
        src/process_run_windows.cpp
        src/http_winhttp.cpp
        src/setup_package_windows.cpp
    )
    set(CYI_CORE_SYSTEM_LIBS wintrust crypt32 version winhttp ole32 shell32 shlwapi uuid advapi32 user32 rstrtmgr bcrypt)
else()
    set(CYI_CORE_SYSTEM
        src/sys_linux.cpp
        src/platform_linux.cpp
        src/http_curl.cpp
        src/setup_package_linux.cpp
    )
    # libcurl is loaded at run time (http_curl.cpp): nothing to link, no headers needed.
    set(CYI_CORE_SYSTEM_LIBS ${CMAKE_DL_LIBS})
endif()

list(APPEND CYI_CORE_SYSTEM src/debian.cpp)
list(APPEND CYI_CORE_SYSTEM src/security.cpp)
list(APPEND CYI_CORE_SYSTEM src/cosign_runner.cpp)
list(APPEND CYI_CORE_SYSTEM src/github_publish.cpp)

add_library(cyinstall_core STATIC
    ${CYI_CORE_PORTABLE}
    ${CYI_CORE_SYSTEM}
    "${CMAKE_CURRENT_BINARY_DIR}/catalog_prerequisites.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/cosign_trust.cpp"
)

# The prerequisite catalog is compiled into the engine.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedFile.cmake")
cyi_embed_file("${PROJECT_SOURCE_DIR}/catalog/prerequisites.json"
               "${CMAKE_CURRENT_BINARY_DIR}/catalog_prerequisites.cpp" cyi_catalog_prerequisites)
cyi_embed_file("${PROJECT_SOURCE_DIR}/catalog/cosign.json"
               "${CMAKE_CURRENT_BINARY_DIR}/cosign_trust.cpp" cyi_cosign_trust)

target_include_directories(cyinstall_core
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_compile_definitions(cyinstall_core PUBLIC
    CYI_ENGINE_VERSION="${PROJECT_VERSION}"
    CYI_PROTOCOL=${CYI_PROTOCOL_VERSION})

# Threads: with libstdc++ linked statically on a glibc before 2.34, std::thread and std::call_once
# only work when the program is linked with libpthread ("Unknown error -1" otherwise).
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(cyinstall_core
    PUBLIC  nlohmann_json::nlohmann_json Threads::Threads
    PRIVATE cyi_miniz cyi_monocypher ${CYI_CORE_SYSTEM_LIBS})

cyi_apply_compile_options(cyinstall_core)
