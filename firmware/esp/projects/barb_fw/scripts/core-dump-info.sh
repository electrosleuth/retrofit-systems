#!/bin/bash

# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

# Prints the symbolicated core dump info from a raw core dump file (.cor) retrieved using the
# CrashReporter BLE service.
# Usage:
#   ./core-dump-info.sh /path/to/binary.elf /path/to/crashX.cor
#
# Note that the binary.elf file is generated next to the binary.bin main firmware file in the build folder
# For proper symbolication, the .elf file needs to be from the same build that generated the .cor file

# need to run the export script to have our PATH all set
IDF_PATH="${IDF_PATH:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)/esp-idf}"
. "${IDF_PATH}/export.sh"

espcoredump.py --chip esp32 info_corefile --core-format raw --core $2 $1