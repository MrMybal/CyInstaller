add_executable(cyinstall_tests
    main.cpp
    test_version.cpp
    test_manifest.cpp
    test_options.cpp
    test_archive.cpp
    test_state.cpp
    test_portable_state.cpp
    test_phase2.cpp
    test_phase3.cpp
    test_phase7.cpp
    test_portable.cpp
    test_packages.cpp
    test_debian.cpp
    test_security.cpp
)
if(WIN32)   # Windows paths and prerequisites detected through the registry
    target_sources(cyinstall_tests PRIVATE test_fs_safety.cpp test_phase4.cpp)
endif()
target_link_libraries(cyinstall_tests PRIVATE cyinstall_core cyi_doctest cyi_miniz)
# Internal headers of the engine (detail:: helpers).
target_include_directories(cyinstall_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/core/src")
target_compile_definitions(cyinstall_tests PRIVATE
    CYI_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
cyi_apply_compile_options(cyinstall_tests)

add_test(NAME unit COMMAND cyinstall_tests)
add_executable(cyi_fake_gh fake_gh.cpp)
target_link_libraries(cyi_fake_gh PRIVATE cyinstall_core)
cyi_apply_compile_options(cyi_fake_gh)

# End-to-end test: installs and uninstalls a sample application in a sandbox.
add_executable(cyi_sample_app sample_app/main.cpp)
cyi_apply_compile_options(cyi_sample_app)

find_package(Python3 COMPONENTS Interpreter QUIET)
find_program(CYI_RECOVERY_XVFB Xvfb)
if(Python3_Interpreter_FOUND AND CYI_BUILD_UI AND (WIN32 OR CYI_RECOVERY_XVFB))
    add_test(NAME setup_recovery
        COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/e2e_setup_recovery.py"
                --cli "$<TARGET_FILE:cyinstall>" --sample-app "$<TARGET_FILE:cyi_sample_app>"
                --work-dir "${CMAKE_CURRENT_BINARY_DIR}/setup_recovery")
    set_tests_properties(setup_recovery PROPERTIES RUN_SERIAL TRUE TIMEOUT 600)
endif()

if(NOT WIN32)
    # Linux: end-to-end tests in Python (tests/e2e_linux), in a sandbox.
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME e2e_linux
        COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/e2e_linux/basic.py"
                --cli "$<TARGET_FILE:cyinstall>" --sample-app "$<TARGET_FILE:cyi_sample_app>"
                --work-dir "${CMAKE_CURRENT_BINARY_DIR}/e2e_linux")
    find_program(CYI_DPKG_DEB dpkg-deb)
    if(CYI_DPKG_DEB)
        add_test(NAME e2e_linux_debian
            COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/e2e_linux/debian.py"
                    --cli "$<TARGET_FILE:cyinstall>" --sample-app "$<TARGET_FILE:cyi_sample_app>"
                    --work-dir "${CMAKE_CURRENT_BINARY_DIR}/e2e_linux_debian")
        set_tests_properties(e2e_linux_debian PROPERTIES TIMEOUT 300)
    endif()
    add_test(NAME e2e_linux_release
        COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/e2e_linux/release.py"
                --cli "$<TARGET_FILE:cyinstall>" --sample-app "$<TARGET_FILE:cyi_sample_app>"
                --work-dir "${CMAKE_CURRENT_BINARY_DIR}/e2e_linux_release")
    add_test(NAME e2e_linux_packages
        COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/e2e_linux/packages.py"
                --cli "$<TARGET_FILE:cyinstall>" --sample-app "$<TARGET_FILE:cyi_sample_app>"
                --work-dir "${CMAKE_CURRENT_BINARY_DIR}/e2e_linux_packages")
    # Real machine-wide installation (pkexec, apt, /opt): only in a throwaway machine (e2e_linux/machine.py).
    option(CYI_TEST_MACHINE "Linux: test the machine scope for real (pkexec without password, apt)" OFF)
    if(CYI_TEST_MACHINE)
        add_test(NAME e2e_linux_machine
            COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/e2e_linux/machine.py"
                    --cli "$<TARGET_FILE:cyinstall>" --sample-app "$<TARGET_FILE:cyi_sample_app>"
                    --work-dir "${CMAKE_CURRENT_BINARY_DIR}/e2e_linux_machine")
        set_tests_properties(e2e_linux_machine PROPERTIES RUN_SERIAL TRUE TIMEOUT 1800)
    endif()
    add_test(NAME portable COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/check_portable.py")
    add_test(NAME messages COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/check_messages.py")
    # Defects found by the audit of 2026-11-28 (registry values, removed components, offline apply,
    # damaged or lost receipt, simultaneous checks, journal cost, cache verification).
    add_test(NAME e2e_regressions
        COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/e2e_regressions.py"
                --cli "$<TARGET_FILE:cyinstall>" --sample-app "$<TARGET_FILE:cyi_sample_app>"
                --work-dir "${CMAKE_CURRENT_BINARY_DIR}/e2e_regressions")
    set_tests_properties(e2e_regressions PROPERTIES TIMEOUT 900)
    # The binaries only need glibc (no libstdc++, libgcc or libcurl); CYI_MAX_GLIBC also bounds its
    # version (tools/build_linux_portable.sh sets 2.28).
    set(CYI_MAX_GLIBC "" CACHE STRING "Linux: newest glibc version the binaries may need (empty: not checked)")
    set(_cyi_binaries "$<TARGET_FILE:cyinstall>")
    if(CYI_BUILD_UI)
        list(APPEND _cyi_binaries "$<TARGET_FILE:cyinstall-ui>")
    endif()
    if(CYI_BUILD_STUDIO)
        list(APPEND _cyi_binaries "$<TARGET_FILE:CyInstallerStudio>")
    endif()
    set(_cyi_glibc "")
    if(CYI_MAX_GLIBC)
        set(_cyi_glibc --max-glibc "${CYI_MAX_GLIBC}")
    endif()
    add_test(NAME linux_binary
        COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/check_linux_binary.py" ${_cyi_glibc} ${_cyi_binaries})
    # Interface: every page in a virtual display (xvfb-run, package xvfb), screenshots in the work folder.
    find_program(CYI_XVFB_RUN xvfb-run)
    if(CYI_BUILD_UI AND CYI_XVFB_RUN)
        add_test(NAME ui_linux
            COMMAND "${CYI_XVFB_RUN}" -a -s "-screen 0 1280x1024x24"
                    "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/ui/capture_linux.py"
                    --cli "$<TARGET_FILE:cyinstall>" --sample-app "$<TARGET_FILE:cyi_sample_app>"
                    --work-dir "${CMAKE_CURRENT_BINARY_DIR}/ui_linux")
    elseif(CYI_BUILD_UI)
        message(STATUS "xvfb-run not found: the ui_linux test is skipped")
    endif()
    return()
endif()

# An application using the C++ client header, for the phase 6 test.
add_executable(cyi_client_app client_app/main.cpp)
target_include_directories(cyi_client_app PRIVATE "${PROJECT_SOURCE_DIR}/client")
target_link_libraries(cyi_client_app PRIVATE shell32)
cyi_apply_compile_options(cyi_client_app)

add_test(NAME e2e
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/e2e/run.ps1"
            -Cli "$<TARGET_FILE:cyinstall>" -SampleApp "$<TARGET_FILE:cyi_sample_app>"
            -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/e2e")

add_test(NAME e2e_phase2
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/e2e/phase2.ps1"
            -Cli "$<TARGET_FILE:cyinstall>" -SampleApp "$<TARGET_FILE:cyi_sample_app>"
            -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/e2e_phase2")

add_test(NAME e2e_phase3
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/e2e/phase3.ps1"
            -Cli "$<TARGET_FILE:cyinstall>" -SampleApp "$<TARGET_FILE:cyi_sample_app>"
            -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/e2e_phase3")

add_test(NAME e2e_phase4
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/e2e/phase4.ps1"
            -Cli "$<TARGET_FILE:cyinstall>" -SampleApp "$<TARGET_FILE:cyi_sample_app>"
            -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/e2e_phase4")

set(_cyi_serial_tests e2e e2e_phase2 e2e_phase3 e2e_phase4)

# Every message of the engine has a French version (tools/check_messages.py), when Python is there.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME messages COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/check_messages.py")
    # The portable sources call no operating system API directly (tools/check_portable.py).
    add_test(NAME portable COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/check_portable.py")
    # Defects found by the audit of 2026-11-28 (registry values, removed components, offline apply,
    # damaged or lost receipt, simultaneous checks, journal cost, cache verification).
    add_test(NAME e2e_regressions
        COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/e2e_regressions.py"
                --cli "$<TARGET_FILE:cyinstall>" --sample-app "$<TARGET_FILE:cyi_sample_app>"
                --work-dir "${CMAKE_CURRENT_BINARY_DIR}/e2e_regressions")
    set_tests_properties(e2e_regressions PROPERTIES TIMEOUT 900)
    list(APPEND _cyi_serial_tests e2e_regressions)
endif()
if(CYI_BUILD_UI)
    # Publication: `cyinstall release` (needs cyinstall-ui.exe for the setups), then the client header.
    add_test(NAME e2e_phase6
        COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/e2e/phase6.ps1"
                -Cli "$<TARGET_FILE:cyinstall>" -ClientApp "$<TARGET_FILE:cyi_client_app>"
                -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/e2e_phase6")
    list(APPEND _cyi_serial_tests e2e_phase6)
    # Startup confirmation, downgrades, key rotation, elevation, lost receipt.
    add_test(NAME e2e_phase7
        COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/e2e/phase7.ps1"
                -Cli "$<TARGET_FILE:cyinstall>" -ClientApp "$<TARGET_FILE:cyi_client_app>"
                -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/e2e_phase7")
    list(APPEND _cyi_serial_tests e2e_phase7)
    # Interface: builds setups with `cyinstall pack` and goes through every page (screenshots in the work folder).
    add_test(NAME ui
        COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/ui/capture.ps1"
                -Cli "$<TARGET_FILE:cyinstall>" -SampleApp "$<TARGET_FILE:cyi_sample_app>"
                -WorkDir "${CMAKE_CURRENT_BINARY_DIR}/ui")
    list(APPEND _cyi_serial_tests ui)
endif()

# The e2e tests share the sandbox registry key: never run them in parallel.
set_tests_properties(${_cyi_serial_tests} PROPERTIES RUN_SERIAL TRUE)
