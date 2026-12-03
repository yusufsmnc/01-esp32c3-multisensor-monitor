idf_component_register(
    SRCS "test_bmp280_compensate.c"
    PRIV_REQUIRES unity bmp280
)

# Same strict warnings as the firmware (main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
