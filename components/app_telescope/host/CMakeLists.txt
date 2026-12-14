cmake_minimum_required(VERSION 3.20)
project(observatory_backend LANGUAGES C)

if(NOT ESP_GSP_COMPONENT_DIR AND DEFINED ENV{ESP_GSP_COMPONENT_DIR})
    set(ESP_GSP_COMPONENT_DIR "$ENV{ESP_GSP_COMPONENT_DIR}")
endif()
if(NOT ESP_GSP_COMPONENT_DIR)
    foreach(candidate IN ITEMS
            "${CMAKE_CURRENT_LIST_DIR}/../../../managed_components/espressif__esp-gsp")
        get_filename_component(candidate "${candidate}" ABSOLUTE)
        if(EXISTS "${candidate}/tools/sim_bridge/CMakeLists.txt")
            set(ESP_GSP_COMPONENT_DIR "${candidate}")
            break()
        endif()
    endforeach()
endif()
if(NOT EXISTS "${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge/CMakeLists.txt")
    message(FATAL_ERROR
        "Install espressif/esp-gsp first, or set ESP_GSP_COMPONENT_DIR")
endif()

add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
gsp_add_backend(observatory_backend
    SOURCES ../app_telescope.c ../opening.c ../album.c ../sky_renderer.c ../discovery_animation.c ../discovery_decoder.c
        ../../app_observation/app_observation.c platform_pc.c
    INCLUDE_DIRECTORIES .. ../include ../../app_observation/include
    SCENES ../ui/main.json)

include("../opening_assets.cmake")
include("../discovery_assets.cmake")
target_sources(observatory_backend PRIVATE "${opening_data_source}" "${discovery_data_source}")
target_compile_features(observatory_backend PRIVATE c_std_11)
target_compile_options(observatory_backend PRIVATE -Wall -Wextra)
find_package(ZLIB REQUIRED)
target_link_libraries(observatory_backend PRIVATE m ZLIB::ZLIB)
