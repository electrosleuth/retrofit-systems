# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

idf_component_register(SRCS "main.cpp"
                            "OESource.cpp" 
                            "MediaApp.cpp"
                            "UISoundSource.cpp"
                        PRIV_REQUIRES esp_driver_i2s esp_driver_gpio esp_psram
                        REQUIRES "bt driver electrosleuth sause elog nlohmann-json esp_adc emio magic_enum"
                        INCLUDE_DIRS "." )

if(NOT "${PROJECT_VER}" MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
    message(FATAL_ERROR "PROJECT_VER must use major.minor.patch format, got '${PROJECT_VER}'")
endif()

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    PROJECT_VERSION_MAJOR=${CMAKE_MATCH_1}
    PROJECT_VERSION_MINOR=${CMAKE_MATCH_2}
    PROJECT_VERSION_PATCH=${CMAKE_MATCH_3}
)

component_compile_options(-std=gnu++20 -mtext-section-literals)
