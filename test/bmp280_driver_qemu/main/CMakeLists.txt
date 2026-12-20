idf_component_register(
    SRCS "test_bmp280_driver.c"
    PRIV_REQUIRES unity bmp280 fake_i2c
)

# Same strict warnings as the firmware (main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
