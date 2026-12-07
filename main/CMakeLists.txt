idf_component_register(
    SRCS "movement_app.c" "movement_idle.c" "movement_log.c" "movement_store.c" "movement_ui.c"
         "../assets/fonts/movement_font_16.c" "../assets/fonts/movement_font_24.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES bsp esp_pm esp_timer nvs_flash
)
string(TIMESTAMP movement_build_date "%Y-%m-%d")
target_compile_definitions(${COMPONENT_LIB} PRIVATE MOVEMENT_BUILD_DATE="${movement_build_date}")
