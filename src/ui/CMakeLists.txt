add_executable(cyinstall-ui
    main.cpp
    bridge.cpp
    strings.cpp
    widgets.cpp
    app.cpp
    page_install.cpp
    page_maintenance.cpp
    page_update.cpp
)
if(WIN32)
    set_target_properties(cyinstall-ui PROPERTIES WIN32_EXECUTABLE TRUE)
    target_sources(cyinstall-ui PRIVATE host_win32.cpp cyinstall-ui.rc)
    target_link_libraries(cyinstall-ui PRIVATE windowscodecs ole32 shell32 shlwapi)
else()
    target_sources(cyinstall-ui PRIVATE host_sdl3.cpp)
endif()

target_link_libraries(cyinstall-ui PRIVATE
    cyinstall_core cyi_cli11 cyi_imgui_backends CyUI::Core CyUI::DocumentViews)
# Internal helpers of the engine (default options, components...).
target_include_directories(cyinstall-ui PRIVATE "${PROJECT_SOURCE_DIR}/src/core/src")
target_compile_definitions(cyinstall-ui PRIVATE
    CYI_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    CYI_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    CYI_VERSION_PATCH=${PROJECT_VERSION_PATCH}
    CYI_ICON_FILE="${PROJECT_SOURCE_DIR}/assets/cyinstaller.ico")
cyi_apply_compile_options(cyinstall-ui)

if(MSVC)
    target_link_options(cyinstall-ui PRIVATE /DEPENDENTLOADFLAG:0x800 /MANIFEST:NO)
endif()

# cyinstall pack expects cyinstall-ui.exe next to cyinstall.exe.
add_dependencies(cyinstall cyinstall-ui)
