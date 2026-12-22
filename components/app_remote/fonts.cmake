# Convert the packed, little-endian font asset with no image tooling in the SDK.
file(READ "${CMAKE_CURRENT_LIST_DIR}/ui/fonts/atlas.bin" atlas HEX)
string(REGEX REPLACE "(..)" "0x\\1," atlas "${atlas}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/atlas.h" "static const unsigned char atlas[] = {${atlas}};\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/ui/fonts/atlas.bin")
