set(discovery_asset_dir "${CMAKE_CURRENT_LIST_DIR}/art/discoveries")
set(discovery_generator "${CMAKE_CURRENT_LIST_DIR}/../../tools/discovery_assets.py")
set(discovery_data_source "${CMAKE_CURRENT_BINARY_DIR}/discovery_pixels.c")

add_custom_command(
    OUTPUT "${discovery_data_source}"
    COMMAND "${Python3_EXECUTABLE}" "${discovery_generator}" embed "${discovery_data_source}"
    DEPENDS "${discovery_generator}"
        "${discovery_asset_dir}/asteroid.rgba.bin"
        "${discovery_asset_dir}/santa.rgba.bin"
        "${discovery_asset_dir}/cat_box.rgba.bin"
        "${discovery_asset_dir}/astronaut_fishing.rgba.bin"
    VERBATIM)
