idf_component_register(
    SRCS "test_mpu6500_convert.c"
    PRIV_REQUIRES unity mpu6500
)

# Same strict warnings as the firmware (main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
