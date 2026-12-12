idf_component_register(
    SRCS "mpu6500.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_i2c
)

# Same strict warnings as main/ (see main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
