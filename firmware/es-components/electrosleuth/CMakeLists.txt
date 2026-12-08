# SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: MPL-2.0

idf_component_register(SRCS "SerialControl.cpp" "BackgroundTask.cpp" "IS31FL3196A.cpp" "BLEServer.cpp"
                            "PCA9575.cpp"
                            "PCAL6416A.cpp"
                            "AIC3204.cpp"
                            "IS31FL3209.cpp"
                            "Biquad.cpp"
                            "HFPApp.cpp"
                            "A2DPApp.cpp"
                            "Timer.cpp"
                            "GPIO.cpp"
                            "Platform.cpp"
                            "PersistentStore.cpp"
                            "BU97550KVM.cpp"
                            "AIC3104Codec.cpp"
                            "AIC3204Codec.cpp"
                            "CRLog.cpp"
                            "BLEOTA.cpp"
                            "CrashReporter.cpp"
                            "MediaCenter.cpp"
                            "Settings.cpp"
                            "RGBLED.cpp"
                            "BufferedWAVFile.cpp"
                            "FactoryReset.cpp"
                            "Status.cpp"
                            "TMP116.cpp"
                            "BackgroundTask.cpp"
                    INCLUDE_DIRS "include"
                    PRIV_INCLUDE_DIRS "include/electrosleuth"
                    PRIV_REQUIRES "esp_driver_i2c bt esp_ringbuf efuse esp_driver_uart mbedtls esp_driver_ledc espcoredump"
                    REQUIRES sause esp-dsp espcoredump emio nlohmann-json bt console app_update fatfs tinywav speexdsp audiofft nvs_flash newlib
                    )

component_compile_options(-std=gnu++20)
