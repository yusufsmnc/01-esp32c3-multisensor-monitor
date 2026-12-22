idf_component_register(
    SRCS "lcd_page.c"
    INCLUDE_DIRS "include"
)

# Same strict warnings as main/ (see main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
