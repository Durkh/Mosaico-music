idf_component_register(SRCS "link.c" "packet.c" "messages.c"
    INCLUDE_DIRS "include"
    REQUIRES app_remote app_config
    PRIV_REQUIRES esp_wifi esp_event esp_netif mdns esp_websocket_client cjson mbedtls nvs_flash esp_timer lwip)
