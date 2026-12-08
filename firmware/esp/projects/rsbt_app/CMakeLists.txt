# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

list(APPEND EXTRA_COMPONENT_DIRS "../../../es-components")
list(APPEND COMPONENTS "main esp_adc_cal bt driver electrosleuth sause nlohmann-json speexdsp emio")
set(PROJECT_VER "1.1.1" CACHE STRING "Project version")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
set(COMPONENTS main)
project(rsbt_app)
