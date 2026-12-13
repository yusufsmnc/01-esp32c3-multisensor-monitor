# Unit-test app for the pure-C MPU-6500 decoding and unit conversion
# (components/mpu6500/mpu6500_convert.c).
# Runs in the Espressif QEMU ESP32-C3 machine (`idf.py qemu`), so the code under test is built
# with the same RISC-V toolchain and flags as the firmware, and no board is needed.
cmake_minimum_required(VERSION 3.22)

# Reuse the firmware's components instead of copying them.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Build only main and what it depends on (same as the IDF unit_test example).
idf_build_set_property(MINIMAL_BUILD ON)
project(mpu6500_convert_qemu)
