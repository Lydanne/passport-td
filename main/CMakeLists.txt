idf_component_register(
    SRCS "movement_app.c" "movement_backup.c" "movement_idle.c" "movement_log.c"
         "movement_store.c" "movement_transfer.c" "movement_ui.c"
         "../assets/fonts/movement_font_16.c" "../assets/fonts/movement_font_24.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "movement_transfer.html"
    PRIV_REQUIRES bsp bootloader_support esp_event esp_http_server esp_netif esp_pm
                  esp_timer esp_wifi mbedtls nvs_flash
)
string(TIMESTAMP movement_build_date "%Y-%m-%d")
target_compile_definitions(${COMPONENT_LIB} PRIVATE MOVEMENT_BUILD_DATE="${movement_build_date}")
