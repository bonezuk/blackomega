#--------------------------------------------------------------------------------------------
# EmbedMetalLib.cmake: turns a compiled Metal library (.metallib) into a C++ source file
# with the bytes in it, so the engine library carries its own shaders and nothing compiles
# them at run time. Run with cmake -P:
#
#   cmake -DIN=<in.metallib> -DOUT=<out.cxx> -DNAME=<symbol> -P EmbedMetalLib.cmake
#
# The output declares "alignas(16) extern const unsigned char NAME[]" and
# "extern const unsigned long NAMESize".
#--------------------------------------------------------------------------------------------

file(READ "${IN}" HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," HEX "${HEX}")
file(WRITE "${OUT}" "alignas(16) extern const unsigned char ${NAME}[] = {${HEX}};\nextern const unsigned long ${NAME}Size = sizeof(${NAME});\n")
