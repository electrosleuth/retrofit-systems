# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

idf_component_register(SRCS "main.cpp"
                            "OESource.cpp" 
                            "MediaApp.cpp"
                            "UISoundSource.cpp"
                        PRIV_REQUIRES esp_driver_i2s esp_driver_gpio esp_psram
                        REQUIRES "bt driver electrosleuth sause nlohmann-json esp_adc emio magic_enum"
                        INCLUDE_DIRS "." )

component_compile_options(-std=gnu++20 -mtext-section-literals)
