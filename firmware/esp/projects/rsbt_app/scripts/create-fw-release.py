#!/usr/bin/env python3

# SPDX-FileCopyrightText: 2022-2026 Jay Coggin <jay@electrosleuth.com>
# SPDX-License-Identifier: GPL-3.0-or-later

# Create a firmware release package with all build artifacts needed for production programming
#       Eg: ./scripts/create-fw-release.py -v v1.0.2 -o release_build

import argparse
import os
import shutil
import subprocess

def get_filename_from_asset_type(version, type):
    return f'CR-{project_name}_{type}_{version}.bin'

# ======================== MAIN

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument('-o', '--output', type=str, required=True,
        help="Path where folder for release will be generated")
    args = parser.parse_args()

    script_dir = os.path.dirname(os.path.realpath(__file__))

    # project name is the name of the folder 2 levels up
    project_name = os.path.basename(os.path.abspath(f'{script_dir}/..'))

    # proj path is 1 up from script dir
    proj_path = os.path.abspath(f'{script_dir}/../')
    build_folder = os.path.abspath(f'{proj_path}/build')

    # delete any existing build folder
    if os.path.exists(build_folder):
        shutil.rmtree(build_folder)

    # get the initial directory
    initial_dir = os.getcwd()
    
    # temporrily change to the project directory
    os.chdir(proj_path)

    # remove any build in the root folder
    os.system(f'rm -rf build')
    
    # perform a clean build
    os.system(f'idf.py build')

    os.chdir(build_folder)

    # run the command "cmake -L -N ." and save the output to a string
    cmake_output = subprocess.check_output(['cmake', '-L', '-N', '.']).decode('utf-8')

    # extract the firmware build version, which will be on a line like: "PROJECT_VER:STRING=0.0.6"
    version_line = [line for line in cmake_output.split('\n') if 'PROJECT_VER:STRING=' in line][0]
    version = 'v' + version_line.split('=')[1]
    print(f'Extracted firmware version: {version}')

    # change back to the original directory
    os.chdir(initial_dir)

    release_folder = f'{os.path.abspath(args.output)}'

    if os.path.exists(release_folder):
        print(f'Release folder already exists. Not overwriting release files - increment the version')
        exit(1)

    print(f'Creating {version} release in {release_folder}')

    # Create the release folder
    os.makedirs(release_folder, exist_ok=True)

    fw_bin_path = f'{build_folder}/{project_name}.bin'
    ota_fw_file_name = f'CR-{project_name}_Firmware_{version}'

    # # call the make-crbin.py script to encrypt the firmware binary and create the .crbin file
    # cr_bin_cmd = f'python3 scripts/make-crbin.py -i {fw_bin_path} -o {release_folder}/{ota_fw_file_name}.crbin -c {args.compat} -v {args.version}'
    # os.system(cr_bin_cmd)

    # # Create a .zip compressed file for the .crbin file
    # zip_cmd = f'zip -j {release_folder}/{ota_fw_file_name}.zip {release_folder}/{ota_fw_file_name}.crbin'
    # os.system(zip_cmd)

    # copy over all partition assets
    shutil.copy(f'{build_folder}/bootloader/bootloader.bin', f'{release_folder}/{get_filename_from_asset_type(version, "Bootloader")}')
    shutil.copy(fw_bin_path, f'{release_folder}/{get_filename_from_asset_type(version, "App")}')
    shutil.copy(f'{build_folder}/partition_table/partition-table.bin', f'{release_folder}/{get_filename_from_asset_type(version, "PartitionTable")}')
    shutil.copy(f'{build_folder}/ota_data_initial.bin', f'{release_folder}/{get_filename_from_asset_type(version, "OTAData")}')

    # Copy over the ELF file for future debugging
    shutil.copy(f'{build_folder}/{project_name}.elf', f'{release_folder}/CR-{project_name}_App_{version}.elf')
