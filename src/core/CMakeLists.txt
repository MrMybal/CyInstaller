# Portable sources: no direct call to the operating system (docs/01-architecture.md §3).
set(CYI_CORE_PORTABLE
    src/error.cpp
    src/text.cpp
    src/version.cpp
    src/manifest.cpp
    src/variables.cpp
    src/conditions.cpp
    src/options.cpp
    src/sha256.cpp
    src/archive.cpp
    src/fs_safety.cpp
    src/fs_util.cpp
    src/events.cpp
    src/state.cpp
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
    # Linux (phase 7): the system layer is not written yet. The portable sources are compiled alone,
    # so that they stay portable.
    add_library(cyinstall_portable OBJECT ${CYI_CORE_PORTABLE})
    target_include_directories(cyinstall_portable PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(cyinstall_portable PRIVATE CYI_ENGINE_VERSION="${PROJECT_VERSION}" CYI_PROTOCOL=${CYI_PROTOCOL_VERSION})
    target_link_libraries(cyinstall_portable PRIVATE nlohmann_json::nlohmann_json cyi_miniz cyi_monocypher)
    cyi_apply_compile_options(cyinstall_portable)
    return()
endif()

add_library(cyinstall_core STATIC
    ${CYI_CORE_PORTABLE}
    ${CYI_CORE_SYSTEM}
    "${CMAKE_CURRENT_BINARY_DIR}/catalog_prerequisites.cpp"
)

# The prerequisite catalog is compiled into the engine.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedFile.cmake")
cyi_embed_file("${PROJECT_SOURCE_DIR}/catalog/prerequisites.json"
               "${CMAKE_CURRENT_BINARY_DIR}/catalog_prerequisites.cpp" cyi_catalog_prerequisites)

target_include_directories(cyinstall_core
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_compile_definitions(cyinstall_core PUBLIC
    CYI_ENGINE_VERSION="${PROJECT_VERSION}"
    CYI_PROTOCOL=${CYI_PROTOCOL_VERSION})

target_link_libraries(cyinstall_core
    PUBLIC  nlohmann_json::nlohmann_json
    PRIVATE cyi_miniz cyi_monocypher ${CYI_CORE_SYSTEM_LIBS})

cyi_apply_compile_options(cyinstall_core)
