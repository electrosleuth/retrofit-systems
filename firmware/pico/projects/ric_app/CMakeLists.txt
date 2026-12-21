# SPDX-FileCopyrightText: 2024-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

# What CMake to start at
cmake_minimum_required(VERSION 3.12)

set(APP_SRC_PATH "${CMAKE_CURRENT_LIST_DIR}/src")
set(INTEGRATIONS_PATH "${APP_SRC_PATH}/integrations")

# Include the subsidiary .cmake file to get the SDK
set(PICO_SDK_PATH ${CMAKE_CURRENT_LIST_DIR}/../../pico-sdk)
include(cmake/pico_sdk_import.cmake)

set(COMMON_SRC_PATH ${CMAKE_CURRENT_LIST_DIR}/../common)

# Include the FreeRTOS Kernel
include_directories(BEFORE ${APP_SRC_PATH})
set(FREERTOS_KERNEL_PATH ${CMAKE_CURRENT_LIST_DIR}/../../FreeRTOS-Kernel)
include(cmake/FreeRTOS_Kernel_import.cmake)
 
# Set the name and version of the project
project(ric_app VERSION 0.2.3)

# Initalise the SDK
pico_sdk_init()
add_subdirectory(rp2040-serial-bootloader)

# Path to common sources shared by Electrosleuth pico projects
set(COMMON_SRC_PATH ${CMAKE_CURRENT_LIST_DIR}/../common)

set(ESCOMPONENTS_DIR ${CMAKE_CURRENT_LIST_DIR}/../../../es-components)
set(MAGIC_ENUM_DIR ${ESCOMPONENTS_DIR}/magic_enum/git)
set(NLOHMANN_JSON_DIR ${ESCOMPONENTS_DIR}/nlohmann-json/git)

# Setup variables for PIO pin definitions-setting prebuild script
set(PREBUILD_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/../../scripts/prebuild.py")
set(REBUILD_PLATFORM_DEFS_FILE "${APP_SRC_PATH}/app_statics.h")
set(PREBUILD_PIO_FILES
    "${INTEGRATIONS_PATH}/common/RadioStateWidgets.pio"
)
# Add a custom command that runs the prebuild script
add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/prebuild_done # Dummy output to trigger this command
    COMMAND ${Python3_EXECUTABLE} ${PREBUILD_SCRIPT} ${RS1_HARDWARE_ID} ${REBUILD_PLATFORM_DEFS_FILE} ${PREBUILD_PIO_FILES}
    DEPENDS ${PREBUILD_SCRIPT} # Script dependency
    COMMENT "Running pre-build script"
)
# Define a custom target that depends on the custom command
add_custom_target(prebuild ALL
    DEPENDS ${CMAKE_BINARY_DIR}/prebuild_done
)
 
# Link the Project to a source file (step 4.6)
add_executable(ric_app
  ${APP_SRC_PATH}/main.cpp
  ${COMMON_SRC_PATH}/pico_platform.cpp
#   ${INTEGRATIONS_PATH}/common/RadioStateWidgets.cpp
  ${COMMON_SRC_PATH}/NVSOnboard.cpp
  ${ESCOMPONENTS_DIR}/electrosleuth/Timer.cpp
#   ${CMAKE_CURRENT_LIST_DIR}/rs_drivers/porsche_cr210.cpp
)

# Link the prebuild target to your main target to ensure the prebuild runs first
add_dependencies(ric_app prebuild)

# The combined-image linker script replaces the Pico SDK script, which normally
# supplies this no-op DSO handle for libstdc++ startup registration.
target_link_options(ric_app PRIVATE "LINKER:--defsym=__dso_handle=0")

set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O2")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O2")
set(CMAKE_BUILD_TYPE Release)

target_include_directories(ric_app PUBLIC
    ${ESCOMPONENTS_DIR}
    ${ESCOMPONENTS_DIR}/electrosleuth/include
    ${ESCOMPONENTS_DIR}/elog/include
    ${ESCOMPONENTS_DIR}/magic_enum/git/include
    ${ESCOMPONENTS_DIR}/emio/git/include
    ${MAGIC_ENUM_DIR}/include
    ${NLOHMANN_JSON_DIR}/include
    ${FREERTOS_KERNEL_PATH}/include
    ${COMMON_SRC_PATH}
    ${APP_SRC_PATH}
    ${INTEGRATIONS_PATH}
    ${INTEGRATIONS_PATH}/common
)

target_compile_definitions(ric_app PRIVATE
    PICO_DEFAULT_I2C_SDA_PIN=20
    PICO_DEFAULT_I2C_SCL_PIN=21
    CRC8_FAST_CALCULATION=1
    RS1_HARDWARE_ID=${RS1_HARDWARE_ID}
    RPI_PICO_PLATFORM=1
    PROJECT_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    PROJECT_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    PROJECT_VERSION_PATCH=${PROJECT_VERSION_PATCH}
    NVS_CORES=1
)

# nlohmann::json instantiates std::map's ABI-sensitive iterator signatures and
# emits GCC's legacy GCC-7.1 psABI-change note on ARM.
target_compile_options(ric_app PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20>
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-psabi>
)

# Link the Project to an extra library (pico_stdlib)
target_link_libraries(ric_app
    pico_stdlib
    pico_stdio
    pico_i2c_slave
    pico_unique_id
    hardware_pio
    hardware_dma
    hardware_pwm
    hardware_adc
    hardware_watchdog
    FreeRTOS-Kernel
    FreeRTOS-Kernel-Heap4
)

pico_generate_pio_header(ric_app ${INTEGRATIONS_PATH}/common/RadioStateWidgets.pio)
pico_generate_pio_header(ric_app ${COMMON_SRC_PATH}/i2c_sniffer.pio)

pico_enable_stdio_uart(ric_app 1)
 
# Enable extra outputs (SWD?)
pico_add_extra_outputs(ric_app)

# Report Flash/RAM usage (with size, percentage of total, and diff vs. the previous build)
# after every build. History is tracked per-target in the build directory.
set(FIRMWARE_SIZE_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/../../scripts/firmware_size.py")
add_custom_command(TARGET ric_app POST_BUILD
    COMMAND ${FIRMWARE_SIZE_SCRIPT}
        --elf $<TARGET_FILE:ric_app>
        --readelf ${CMAKE_READELF}
        --nm ${CMAKE_NM}
        --name $<TARGET_FILE_NAME:ric_app>
        --history ${CMAKE_BINARY_DIR}/firmware_size_history.csv
    VERBATIM
)

# Sets the custom linker script that makes the binary compatible with our serial bootloader as opposed
# to the default standalone run location.
if(BUILD_BOOTLOADER_COMBINED)
    bootloader_build_combined(ric_app)
endif()