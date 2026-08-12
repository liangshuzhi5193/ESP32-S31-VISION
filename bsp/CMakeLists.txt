idf_component_register(
    SRCS "s31_vision.c" "display.c" "camera.c"
    INCLUDE_DIRS "include"
    REQUIRES
        esp_driver_gpio
        esp_driver_spi
        esp_lcd
        esp_video
)
