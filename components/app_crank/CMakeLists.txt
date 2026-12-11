idf_component_register(SRCS "app_crank.c"
    INCLUDE_DIRS "include"
    REQUIRES app_telescope
    PRIV_REQUIRES esp_timer freertos log mosaico_module_drive_gen)
