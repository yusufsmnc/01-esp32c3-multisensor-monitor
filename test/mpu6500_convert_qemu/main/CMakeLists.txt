idf_component_register(
    SRCS "test_mpu6500_convert.c" "test_mpu6500_calib.c"
    # The calibration header is private to the driver component; only this test app looks inside.
    PRIV_INCLUDE_DIRS "../../../components/mpu6500/priv_include"
    PRIV_REQUIRES unity mpu6500
)

# Same strict warnings as the firmware (main/CMakeLists.txt).
target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wdouble-promotion)
