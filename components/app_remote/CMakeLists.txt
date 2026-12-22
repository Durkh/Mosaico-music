idf_component_register(SRCS "model.c" "levels.c" "views.c" "remote_ui.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp)
include(fonts.cmake)
target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(${COMPONENT_LIB} PRIVATE m)
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/gsp_bundle.cmake")
mosaico_gsp_add_ui_bundle(${COMPONENT_LIB} "ui/main.json")
