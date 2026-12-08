idf_component_register(
    SRCS "main.c" "game.c" "gfx.c" "sfx.c" "battery.c" "battery_level.c"
    INCLUDE_DIRS "."
    REQUIRES bsp nvs_flash esp_timer esp_lcd esp_driver_usb_serial_jtag
)
