# Embeds a file in C++ as a byte array: cyi_embed_file(<input> <output.cpp> <symbol>)
# The generated file defines:
#   extern const unsigned char <symbol>[];  extern const unsigned long long <symbol>_size;
function(cyi_embed_file input output symbol)
    file(READ "${input}" content HEX)
    string(LENGTH "${content}" hex_length)
    math(EXPR size "${hex_length} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${content}")
    string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n    " bytes "${bytes}")
    file(WRITE "${output}.tmp"
        "// Generated from ${input} - do not edit.\n"
        "extern const unsigned char ${symbol}[] = {\n    ${bytes}0x00\n};\n"
        "extern const unsigned long long ${symbol}_size = ${size};\n")
    configure_file("${output}.tmp" "${output}" COPYONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${input}")
endfunction()
