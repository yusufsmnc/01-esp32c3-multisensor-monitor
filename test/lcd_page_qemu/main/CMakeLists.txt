idf_component_register(
    SRCS "test_lcd_page.c"
    PRIV_REQUIRES unity lcd_page
)

# Same strict warnings as the firmware (main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
