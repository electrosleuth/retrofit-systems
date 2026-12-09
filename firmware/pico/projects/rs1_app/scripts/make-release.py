#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2025-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import shutil
import subprocess
import sys
import re
import argparse

def get_cmake_version():
    output = subprocess.run(["cmake", "--system-information"], capture_output=True, text=True)
    match = re.search(r"CMAKE_PROJECT_VERSION:STATIC=(\d+\.\d+(?:\.\d+)?)", output.stdout)
    return match.group(1) if match else None

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('--tmp', "-t", type=str, required=False, default="../build_tmp",
      help="Directory where build folder should be created")
    parser.add_argument('--output', "-o", type=str, required=True,
      help="Folder where output files will be copied")

    args = parser.parse_args()

    # get the directory of the script
    script_dir = os.path.dirname(os.path.realpath(__file__))

    # create a temp directory where we'll build
    tmp_dir = os.path.abspath(args.tmp)

    # get the output directory from the arguments
    output_dir = os.path.abspath(args.output)

    # remove the old build directory if it exists
    if os.path.exists(tmp_dir):
        shutil.rmtree(tmp_dir)
    if os.path.exists(output_dir):
        shutil.rmtree(output_dir)

    # create the new build directory
    os.makedirs(tmp_dir, exist_ok=True)
    os.makedirs(output_dir, exist_ok=True)

    # save current directory to return to it later
    original_dir = os.getcwd()

    # change to tmp_dir (equivalent to pushd)
    os.chdir(tmp_dir)

    # configure cmake
    cmake_configure_cmd = [
        "cmake",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DBUILD_BOOTLOADER_COMBINED=ON",
        "-DRS1_HARDWARE_ID=RS1_HARDWARE_ID_CPN_A208_RS1_REVE",
        f"{script_dir}/../"
    ]

    subprocess.run(cmake_configure_cmd, check=True)

    # build the release using cmake
    cmake_build_cmd = ["cmake", "--build", ".", "--target", "all", "--", "-j", "4"]
    subprocess.run(cmake_build_cmd, check=True)

    version = get_cmake_version()
    print(f"Firmware version: {version}")

    # copy the rs1_app_combined.elf into our release_dir and give it the name RS1Copro.elf
    shutil.copy("rs1_app_combined.elf", f"{output_dir}/rs1_app_combined_v{version}.elf")

    shutil.copy("rs1_app_app.bin", f"{output_dir}/rs1_app_only_v{version}.bin")

    # change back to original directory (equivalent to popd)
    os.chdir(original_dir)

    # remove the build directory when done
    shutil.rmtree(tmp_dir)