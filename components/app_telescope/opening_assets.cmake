find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

set(opening_assets_dir "${CMAKE_CURRENT_LIST_DIR}/art/opening")
set(opening_generator "${CMAKE_CURRENT_LIST_DIR}/../../tools/embed_opening.py")
set(opening_frames
    "${opening_assets_dir}/01_night_watch.rgb565.bin"
    "${opening_assets_dir}/02_christmas_eve.rgb565.bin"
    "${opening_assets_dir}/03_at_eyepiece.rgb565.bin")
set(opening_data_source "${CMAKE_CURRENT_BINARY_DIR}/opening_pixels.c")

add_custom_command(
    OUTPUT "${opening_data_source}"
    COMMAND "${Python3_EXECUTABLE}" "${opening_generator}" "${opening_data_source}" ${opening_frames}
    DEPENDS "${opening_generator}" ${opening_frames}
    VERBATIM)
