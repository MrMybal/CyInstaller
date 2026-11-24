# Third-party dependencies, pinned by version and SHA-256.
#
# Archives without a CMakeLists.txt (or with SOURCE_SUBDIR pointing to a folder
# that does not exist) are only downloaded by FetchContent_MakeAvailable; we
# then declare our own minimal targets for them.
include(FetchContent)

# nlohmann/json — JSON parsing
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")

# miniz — zip archives (amalgamated release, no CMakeLists.txt)
FetchContent_Declare(miniz
    URL https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
    URL_HASH SHA256=ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# CLI11 — command line parsing (single header)
FetchContent_Declare(cli11
    URL https://github.com/CLIUtils/CLI11/releases/download/v2.4.2/CLI11.hpp
    URL_HASH SHA256=3935283e4c9db7089ed304476dbab2805c9311c41b125a55e92da4659df0d660
    DOWNLOAD_NO_EXTRACT TRUE)

# Monocypher — Ed25519 signatures (standard Ed25519 from src/optional)
FetchContent_Declare(monocypher
    URL https://monocypher.org/download/monocypher-4.0.2.tar.gz
    URL_HASH SHA256=38d07179738c0c90677dba3ceb7a7b8496bcfea758ba1a53e803fed30ae0879c
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR _cyi_not_used)

set(_cyi_deps nlohmann_json miniz cli11 monocypher)

# doctest — unit tests (header only; its own CMake project is not used)
if(CYI_BUILD_TESTS)
    FetchContent_Declare(doctest
        URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
        URL_HASH SHA256=632ed2c05a7f53fa961381497bf8069093f0d6628c5f26286161fbd32a560186
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR _cyi_not_used)
    list(APPEND _cyi_deps doctest)
endif()

FetchContent_MakeAvailable(${_cyi_deps})

# CyUI — the interface of cyinstall-ui.exe (Dear ImGui is the copy bundled with CyUI).
if(CYI_BUILD_UI)
    set(CYUI_BUILD_DEMO OFF CACHE BOOL "" FORCE)
    set(CYUI_BUILD_AUDIO OFF CACHE BOOL "" FORCE)
    set(CYUI_BUILD_GALLERY OFF CACHE BOOL "" FORCE)
    set(CYUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(CYUI_MODULES "DocumentViews" CACHE STRING "" FORCE)   # Markdown changelog
    FetchContent_Declare(cyui
        URL https://github.com/MrMybal/CyUI/archive/14e1c6f02e4ac779c9cb12e9e83e4cc9c134cade.tar.gz
        URL_HASH SHA256=5209f39868acc55737b5f33e1c15765b8a8a3cb9f602c76e3e29b579fbd4ab11
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(cyui)

    if(WIN32)   # Win32 + DirectX 11
        add_library(cyi_imgui_backends STATIC
            "${cyui_SOURCE_DIR}/third_party/imgui/backends/imgui_impl_win32.cpp"
            "${cyui_SOURCE_DIR}/third_party/imgui/backends/imgui_impl_dx11.cpp")
        target_include_directories(cyi_imgui_backends SYSTEM PUBLIC "${cyui_SOURCE_DIR}/third_party/imgui/backends")
        target_link_libraries(cyi_imgui_backends PUBLIC cyui_imgui d3d11 dxgi d3dcompiler dwmapi)
        if(MSVC)
            target_compile_options(cyi_imgui_backends PRIVATE /W0)
        endif()
    else()      # SDL3 + its renderer (same SDL revision as CyUI's examples), linked statically
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
        set(SDL_TESTS OFF CACHE BOOL "" FORCE)
        set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(cyi_sdl3
            URL https://codeload.github.com/libsdl-org/SDL/tar.gz/fa2c02bb6e21974a89ea9824bc53c9932abe5f9c
            URL_HASH SHA256=d246967187a4f37cc850608dbaf5cff9d1df4d731259903d25539755cdfcc657
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
        FetchContent_MakeAvailable(cyi_sdl3)
        add_library(cyi_imgui_backends STATIC
            "${cyui_SOURCE_DIR}/third_party/imgui-sdl3/imgui_impl_sdl3.cpp"
            "${cyui_SOURCE_DIR}/third_party/imgui-sdl3/imgui_impl_sdlrenderer3.cpp")
        target_include_directories(cyi_imgui_backends SYSTEM PUBLIC
            "${cyui_SOURCE_DIR}/third_party/imgui-sdl3" "${cyui_SOURCE_DIR}/third_party/stb")
        target_link_libraries(cyi_imgui_backends PUBLIC cyui_imgui SDL3::SDL3-static)
    endif()
endif()

add_library(cyi_miniz STATIC "${miniz_SOURCE_DIR}/miniz.c")
target_include_directories(cyi_miniz SYSTEM PUBLIC "${miniz_SOURCE_DIR}")
if(MSVC)
    target_compile_options(cyi_miniz PRIVATE /W0)
endif()

add_library(cyi_monocypher STATIC
    "${monocypher_SOURCE_DIR}/src/monocypher.c"
    "${monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c")
target_include_directories(cyi_monocypher SYSTEM PUBLIC
    "${monocypher_SOURCE_DIR}/src" "${monocypher_SOURCE_DIR}/src/optional")
if(MSVC)
    target_compile_options(cyi_monocypher PRIVATE /W0)
endif()

add_library(cyi_cli11 INTERFACE)
target_include_directories(cyi_cli11 SYSTEM INTERFACE "${cli11_SOURCE_DIR}")

if(CYI_BUILD_TESTS)
    add_library(cyi_doctest INTERFACE)
    target_include_directories(cyi_doctest SYSTEM INTERFACE "${doctest_SOURCE_DIR}")
endif()
