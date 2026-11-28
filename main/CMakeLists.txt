idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES spi_flash esp_app_format esp_timer
)

# Stricter warnings for project code only (ESP-IDF already enables -Wall).
# -Wdouble-promotion: the ESP32-C3 has no FPU, so an implicit float->double
# promotion silently pulls in slow software double arithmetic.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
