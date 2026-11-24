# Common compile settings applied to CyInstaller targets (not to third-party code).
function(cyi_apply_compile_options target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc
            /wd4251)
        target_compile_definitions(${target} PRIVATE
            UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS
            WIN32_LEAN_AND_MEAN NOMINMAX
            _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()
endfunction()
