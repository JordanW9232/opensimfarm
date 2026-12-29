# Writes image_builtin.cpp: the PNGs in engine/images/<edition>/build-modes as byte arrays, in the order given
# (see src/ui/BuildModeIcons.cpp).
#   cmake -DOUT=<file> -DFILES="<a.png>;<b.png>" -P EmbedImages.cmake
set(body "// made by tools/EmbedImages.cmake from engine/images/*/build-modes/*.png - do not edit\nnamespace osf {\nstruct BuiltinImage { const unsigned char* data; unsigned long size; };\n")
set(list "")
set(n 0)
foreach(f IN LISTS FILES)
    file(READ "${f}" hex HEX)
    # a PNG's signature and header start: 24 x 24 pixels
    if(NOT hex MATCHES "^89504e470d0a1a0a0000000d494844520000001800000018")
        message(FATAL_ERROR "${f} must be a PNG of 24 x 24 pixels")
    endif()
    string(LENGTH "${hex}" len)
    math(EXPR size "${len} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
    string(APPEND body "static const unsigned char kImage${n}[] = {${hex}0};\n")
    string(APPEND list "    { kImage${n}, ${size}ul },\n")
    math(EXPR n "${n} + 1")
endforeach()
string(APPEND body "extern const BuiltinImage kBuiltinImages[] = {\n${list}};\nextern const int kBuiltinImageCount = ${n};\n}\n")
file(WRITE "${OUT}.tmp" "${body}")
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OUT}.tmp" "${OUT}")
file(REMOVE "${OUT}.tmp")
