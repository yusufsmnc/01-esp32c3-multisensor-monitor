idf_component_register(
    SRCS "app_button.c" "app_i2c.c" "app_led.c" "main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES spi_flash esp_app_format esp_timer esp_driver_gpio esp_driver_i2c bmp280 lcd1602 lcd_page mpu6500
)

# Stricter warnings for project code only (ESP-IDF already enables -Wall).
# -Wdouble-promotion: the ESP32-C3 has no FPU, so an implicit float->double
# promotion silently pulls in slow software double arithmetic.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
