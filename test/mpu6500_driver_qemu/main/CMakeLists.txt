idf_component_register(
    SRCS "test_mpu6500_driver.c"
    PRIV_REQUIRES unity mpu6500 fake_i2c
)

# Same strict warnings as the firmware (main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
