idf_component_register(SRCS "main.c" "setup.c" "controller.c"
    PRIV_REQUIRES app_config app_display app_remote app_link esp_new_jpeg esp_timer esp_iris esp_mosaico_app_recovery
        esp_mosaico_gsp_bundle esp_mosaico_gsp_iris mbedtls nvs_flash log)
