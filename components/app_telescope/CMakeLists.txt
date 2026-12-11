idf_component_register(SRCS "app_telescope.c" "opening.c" "sky_renderer.c" "discovery_animation.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp app_observation)
include("opening_assets.cmake")
include("discovery_assets.cmake")
target_sources(${COMPONENT_LIB} PRIVATE "${opening_data_source}" "${discovery_data_source}")
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/gsp_bundle.cmake")
mosaico_gsp_add_ui_bundle(${COMPONENT_LIB} "ui/main.json")
