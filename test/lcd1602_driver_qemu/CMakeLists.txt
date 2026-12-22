# Unit-test app for the lcd1602 driver (components/lcd1602/lcd1602.c) on a simulated display
# (test/components/fake_lcd): timing, resets in the middle of a transfer and error paths.
# Runs in the Espressif QEMU ESP32-C3 machine (`idf.py qemu`), no board needed.
cmake_minimum_required(VERSION 3.22)

# Reuse the firmware's components instead of copying them; test/components holds the simulated display.
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../components"
    "${CMAKE_CURRENT_LIST_DIR}/../components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Build only main and what it depends on (same as the IDF unit_test example).
idf_build_set_property(MINIMAL_BUILD ON)
project(lcd1602_driver_qemu)
