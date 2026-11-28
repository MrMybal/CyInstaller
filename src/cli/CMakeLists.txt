add_executable(cyinstall
    main.cpp
    console_prompt.cpp
    relocation.cpp
)
if(WIN32)
    target_sources(cyinstall PRIVATE cyinstall.rc)
    target_link_libraries(cyinstall PRIVATE shell32)
endif()

target_link_libraries(cyinstall PRIVATE cyinstall_core cyi_cli11)
target_compile_definitions(cyinstall PRIVATE
    CYI_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    CYI_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    CYI_VERSION_PATCH=${PROJECT_VERSION_PATCH})
cyi_apply_compile_options(cyinstall)
add_custom_command(TARGET cyinstall POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PROJECT_SOURCE_DIR}/licenses/cosign-LICENSE.txt" "$<TARGET_FILE_DIR:cyinstall>/cosign-LICENSE.txt")

if(MSVC)
    # Load system DLLs from System32 only (DLL planting protection), see docs/09-security.md §6.
    # The application manifest is embedded by cyinstall.rc.
    target_link_options(cyinstall PRIVATE /DEPENDENTLOADFLAG:0x800 /MANIFEST:NO)
endif()
