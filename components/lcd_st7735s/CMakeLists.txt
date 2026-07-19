idf_component_register(SRCS "lcd_st7735s.c" "font_8x16.c"
                    INCLUDE_DIRS "."
                    REQUIRES esp_driver_gpio esp_driver_spi)