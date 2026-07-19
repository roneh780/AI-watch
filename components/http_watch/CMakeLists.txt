idf_component_register(SRCS "http_watch.c"
                    INCLUDE_DIRS "."
                    REQUIRES esp_wifi esp_http_server nvs_flash esp_netif esp_event lwip)