# SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: MPL-2.0

idf_component_register(SRCS "ToneGenerator.cpp" "Loopback.cpp" "Server.cpp"
                            "GainSmoother.cpp"
                            "SampleRateConverter.cpp"
                            "resample.cpp"
                            "Client.cpp"
                            "Loopback.cpp"
                            "ToneGenerator.cpp"
                            "src.c"
                            "SSLog.cpp"
                    PRIV_REQUIRES esp_driver_i2s esp_driver_gpio
                    INCLUDE_DIRS "include"
                    PRIV_INCLUDE_DIRS "include/sause"
                    REQUIRES "esp-dsp esp_timer emio")

component_compile_options(-std=gnu++20 -Ofast -mtext-section-literals)