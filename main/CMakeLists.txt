idf_component_register(
    SRCS "main.c" "gfx.c" "applist.c"
    INCLUDE_DIRS "."
    REQUIRES bsp app_update esp_app_format esp_partition esp_timer esp_lcd
)
