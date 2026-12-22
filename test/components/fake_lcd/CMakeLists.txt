idf_component_register(
    SRCS "fake_lcd.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio
    PRIV_REQUIRES esp_rom esp_timer
)

# Same strict warnings as the firmware (main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)

# Redirect every call to these functions to __wrap_<name>() in fake_lcd.c (ADR-024), so the driver is compiled from the
# unmodified firmware source. The last three are used by ESP-IDF itself too: outside a test they call the original.
foreach(func
        gpio_config
        gpio_set_level
        esp_rom_delay_us
        esp_timer_get_time
        vTaskDelay)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${func}")
endforeach()
