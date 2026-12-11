idf_component_register(SRCS "app_telescope.c" "sky_renderer.c" "art/santa_pixels.c" "art/asteroid_pixels.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp app_observation)
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/gsp_bundle.cmake")
mosaico_gsp_add_ui_bundle(${COMPONENT_LIB} "ui/main.json")
