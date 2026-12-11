idf_component_register(SRCS "app_crank.c" "crank_return.c"
    INCLUDE_DIRS "include"
    REQUIRES app_telescope
    PRIV_REQUIRES esp_driver_gpio esp_iris esp_rom esp_timer freertos log mosaico_module_drive_gen)
