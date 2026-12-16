idf_component_register(SRCS "app_crank.c" "crank_discovery.c" "crank_return.c" "round_trace.c" "startup_trace.c" "trace_store.c"
    INCLUDE_DIRS "include"
    REQUIRES app_telescope
    PRIV_REQUIRES nvs_flash esp_driver_gpio esp_iris esp_rom esp_timer freertos log
                  esp-mosaico-bsp mosaico_module_mgr mosaico_module_drive_gen)
