idf_component_register(
    SRCS "fake_i2c.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_i2c
)

# Same strict warnings as the firmware (main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)

# Redirect every call to these four ESP-IDF functions to __wrap_<name>() in fake_i2c.c. The linker does this, so the
# drivers under test are compiled from the unmodified firmware sources. INTERFACE: applies to the final link of any
# app that uses this component; the firmware itself never does.
foreach(func
        i2c_master_bus_add_device
        i2c_master_bus_rm_device
        i2c_master_transmit
        i2c_master_transmit_receive)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${func}")
endforeach()
