# Top-level ESP-IDF project for the BACnet/Modbus Thermostat.
#
# Prerequisites:
#   - ESP-IDF v5.2+   : source $IDF_PATH/export.sh
#
# Build:
#   idf.py set-target esp32c6
#   idf.py menuconfig        # Component config -> "BACnet/Modbus Thermostat"
#   idf.py build flash monitor
#
# No ESP-Matter / Thread: this is a wired RS-485 fieldbus device.
cmake_minimum_required(VERSION 3.16)

set(PROJECT_VER "0.1.0")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(bacnet_modbus_thermostat)
