# Unit-test app for the MPU-6500 driver (components/mpu6500/mpu6500.c) on a simulated I2C bus
# (test/components/fake_i2c): error paths that are hard to produce on the board.
# Runs in the Espressif QEMU ESP32-C3 machine (`idf.py qemu`), no board needed.
cmake_minimum_required(VERSION 3.22)

# Reuse the firmware's components instead of copying them; test/components holds the simulated bus.
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../components"
    "${CMAKE_CURRENT_LIST_DIR}/../components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Build only main and what it depends on (same as the IDF unit_test example).
idf_build_set_property(MINIMAL_BUILD ON)
project(mpu6500_driver_qemu)
