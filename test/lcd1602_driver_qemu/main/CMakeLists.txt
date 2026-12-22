idf_component_register(
    SRCS "test_lcd1602_driver.c"
    PRIV_REQUIRES unity lcd1602 fake_lcd
)

# Same strict warnings as the firmware (main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
