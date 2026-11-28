add_library(cyinstaller_studio_project STATIC project.cpp self_update.cpp)
target_include_directories(cyinstaller_studio_project PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(cyinstaller_studio_project PUBLIC cyinstall_core)
cyi_apply_compile_options(cyinstaller_studio_project)

add_executable(CyInstallerStudio main.cpp studio.cpp dialogs.cpp ../ui/bridge.cpp)
target_include_directories(CyInstallerStudio PRIVATE "${PROJECT_SOURCE_DIR}/src/ui")
target_link_libraries(CyInstallerStudio PRIVATE cyinstaller_studio_project cyi_cli11 cyi_imgui_backends CyUI::Core CyUI::DocumentViews)
target_compile_definitions(CyInstallerStudio PRIVATE CYI_ICON_FILE="${PROJECT_SOURCE_DIR}/assets/cyinstaller.ico")
if(WIN32)
    set_target_properties(CyInstallerStudio PROPERTIES WIN32_EXECUTABLE TRUE)
    target_sources(CyInstallerStudio PRIVATE ../ui/host_win32.cpp studio.rc)
    target_link_libraries(CyInstallerStudio PRIVATE windowscodecs ole32 shell32 shlwapi)
    if(MSVC)
        target_link_options(CyInstallerStudio PRIVATE /DEPENDENTLOADFLAG:0x800 /MANIFEST:NO)
    endif()
else()
    target_sources(CyInstallerStudio PRIVATE ../ui/host_sdl3.cpp)
endif()
add_dependencies(CyInstallerStudio cyinstall cyinstall-ui)
cyi_apply_compile_options(CyInstallerStudio)
add_custom_command(TARGET CyInstallerStudio POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:CyInstallerStudio>/templates"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PROJECT_SOURCE_DIR}/templates/.github/workflows/sign-release.yml" "$<TARGET_FILE_DIR:CyInstallerStudio>/templates/sign-release.yml")

if(WIN32)
    set(_studio_os win)
else()
    set(_studio_os linux)
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$" OR CMAKE_GENERATOR_PLATFORM STREQUAL "ARM64")
    set(_studio_arch arm64)
else()
    set(_studio_arch x64)
endif()
add_custom_target(studio_bundle
    COMMAND "${CMAKE_COMMAND}"
        "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DBUNDLE_DIR=${CMAKE_BINARY_DIR}/studio-dist/CyInstallerStudio-${PROJECT_VERSION}-${_studio_os}-${_studio_arch}"
        "-DSTUDIO=$<TARGET_FILE:CyInstallerStudio>"
        "-DENGINE=$<TARGET_FILE:cyinstall>"
        "-DUPDATER=$<TARGET_FILE:cyinstall-ui>"
        -P "${PROJECT_SOURCE_DIR}/cmake/BundleStudio.cmake"
    DEPENDS CyInstallerStudio cyinstall cyinstall-ui
    COMMENT "Packaging CyInstallerStudio and its local release engine"
    VERBATIM)

if(CYI_BUILD_TESTS)
    add_executable(cyinstaller_studio_tests ../../tests/main.cpp ../../tests/test_studio.cpp)
    target_link_libraries(cyinstaller_studio_tests PRIVATE cyinstaller_studio_project cyi_doctest)
    cyi_apply_compile_options(cyinstaller_studio_tests)
    add_test(NAME studio_project COMMAND cyinstaller_studio_tests)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_dependencies(CyInstallerStudio cyi_sample_app)
        add_test(NAME studio_generation COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tests/e2e_studio.py"
            --studio "$<TARGET_FILE:CyInstallerStudio>" --engine "$<TARGET_FILE:cyinstall>" --sample "$<TARGET_FILE:cyi_sample_app>"
            --work "${CMAKE_BINARY_DIR}/studio-acceptance")
        set_tests_properties(studio_generation PROPERTIES TIMEOUT 240)
        add_test(NAME studio_portable COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tests/e2e_portable.py"
            --studio "$<TARGET_FILE:CyInstallerStudio>" --engine "$<TARGET_FILE:cyinstall>" --sample "$<TARGET_FILE:cyi_sample_app>"
            --work "${CMAKE_BINARY_DIR}/portable-acceptance")
        set_tests_properties(studio_portable PROPERTIES TIMEOUT 240)
        foreach(mode github root)
            add_test(NAME studio_portable_${mode} COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tests/e2e_portable.py"
                --studio "$<TARGET_FILE:CyInstallerStudio>" --engine "$<TARGET_FILE:cyinstall>" --sample "$<TARGET_FILE:cyi_sample_app>"
                --work "${CMAKE_BINARY_DIR}/portable-${mode}-acceptance" --verification-mode ${mode})
            set_tests_properties(studio_portable_${mode} PROPERTIES TIMEOUT 240)
        endforeach()
        add_test(NAME signing_github_broker COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tests/e2e_github_signing.py"
            --cli "$<TARGET_FILE:cyinstall>" --gh "$<TARGET_FILE:cyi_fake_gh>" --sample "$<TARGET_FILE:cyi_sample_app>"
            --work "${CMAKE_BINARY_DIR}/security-acceptance")
        set_tests_properties(signing_github_broker PROPERTIES TIMEOUT 180)
    endif()
endif()
