add_library(cyinstall_core STATIC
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
    src/http_winhttp.cpp
    src/platform_windows.cpp
    src/process_windows.cpp
    src/events.cpp
    src/state.cpp
    src/context.cpp
    src/glob.cpp
    src/transaction.cpp
    src/integration.cpp
    src/process_run_windows.cpp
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
    src/platform_query_windows.cpp
    src/prereq.cpp
    src/op_prereq.cpp
    src/setup_package.cpp
    src/release.cpp
    src/messages.cpp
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
    PRIVATE cyi_miniz cyi_monocypher wintrust crypt32 version winhttp bcrypt ole32 shell32 shlwapi uuid advapi32 user32 rstrtmgr)

cyi_apply_compile_options(cyinstall_core)
