# SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: MPL-2.0

# ESP-IDF component. Pico SDK projects use elog header-only by adding include/ to their
# include path (history.cpp is ESP-IDF only).
idf_component_register(SRCS "history.cpp"
                    INCLUDE_DIRS "include"
                    REQUIRES emio esp_timer freertos
                    PRIV_REQUIRES log esp_common)

component_compile_options(-std=gnu++20)
